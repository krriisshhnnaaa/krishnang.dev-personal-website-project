#include "auth_utils.hpp"

#include <drogon/HttpController.h>
#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>

#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

struct RequestedItem {
    int64_t productId{0};
    int quantity{0};
};

struct ResolvedOrderItem {
    int64_t productId{0};
    std::string slug;
    std::string name;
    int quantity{0};
    int unitPriceCents{0};
    int lineTotalCents{0};
    std::string currency;
};

Json::Value productRowToJson(const drogon::orm::Row &row) {
    Json::Value item(Json::objectValue);
    item["id"] = static_cast<Json::Int64>(row["id"].as<int64_t>());
    item["slug"] = row["slug"].as<std::string>();
    item["name"] = row["name"].as<std::string>();
    item["category"] = row["category"].as<std::string>();
    item["description"] = row["description"].isNull() ? "" : row["description"].as<std::string>();
    item["price_cents"] = row["price_cents"].as<int>();
    item["currency"] = row["currency"].as<std::string>();
    item["active"] = row["active"].as<bool>();
    item["created_at"] = row["created_at"].isNull() ? "" : row["created_at"].as<std::string>();

    Json::Value metadata(Json::objectValue);
    if (!row["metadata"].isNull()) {
        const std::string rawMeta = row["metadata"].as<std::string>();
        if (!rawMeta.empty()) {
            Json::CharReaderBuilder builder;
            std::string errs;
            std::istringstream iss(rawMeta);
            Json::Value parsed;
            if (Json::parseFromStream(builder, iss, &parsed, &errs) && parsed.isObject()) {
                metadata = parsed;
            }
        }
    }
    item["metadata"] = metadata;
    return item;
}

bool parseRequestedItems(
    const Json::Value &payload,
    std::vector<RequestedItem> &outItems,
    std::string &outError) {
    std::map<int64_t, int> merged;

    auto addOne = [&](const Json::Value &entry) -> bool {
        if (!entry.isObject()) {
            outError = "Each item must be a JSON object";
            return false;
        }
        int64_t pid = 0;
        const Json::Value &pidVal = entry["product_id"];
        if (pidVal.isIntegral()) {
            pid = pidVal.asInt64();
        } else if (pidVal.isString() && !pidVal.asString().empty()) {
            try {
                pid = std::stoll(pidVal.asString());
            } catch (...) {
                pid = 0;
            }
        }
        if (pid <= 0) {
            outError = "Each item requires a valid positive product_id";
            return false;
        }

        int qty = 1;
        if (entry.isMember("quantity") && !entry["quantity"].isNull()) {
            const Json::Value &qtyVal = entry["quantity"];
            if (qtyVal.isIntegral()) {
                qty = qtyVal.asInt();
            } else if (qtyVal.isString() && !qtyVal.asString().empty()) {
                try {
                    qty = std::stoi(qtyVal.asString());
                } catch (...) {
                    qty = 0;
                }
            } else {
                qty = 0;
            }
        }
        if (qty < 1 || qty > 99) {
            outError = "Quantity must be between 1 and 99";
            return false;
        }

        int &acc = merged[pid];
        if (acc + qty > 99) {
            outError = "Total quantity per product cannot exceed 99";
            return false;
        }
        acc += qty;
        return true;
    };

    if (payload.isMember("items")) {
        const Json::Value &items = payload["items"];
        if (!items.isArray() || items.empty()) {
            outError = "Order items must be a non-empty array";
            return false;
        }
        if (items.size() > 50) {
            outError = "Order cannot contain more than 50 line items";
            return false;
        }
        for (const auto &entry : items) {
            if (!addOne(entry)) {
                return false;
            }
        }
    } else if (payload.isMember("product_id")) {
        if (!addOne(payload)) {
            return false;
        }
    } else {
        outError = "Provide items array or product_id";
        return false;
    }

    outItems.clear();
    outItems.reserve(merged.size());
    for (const auto &[pid, qty] : merged) {
        outItems.push_back(RequestedItem{pid, qty});
    }
    return !outItems.empty();
}

}  // namespace

class ShopController : public drogon::HttpController<ShopController> {
  public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(ShopController::listProducts, "/api/shop/products", drogon::Get);
    ADD_METHOD_TO(ShopController::listProducts, "/api/products", drogon::Get);
    ADD_METHOD_TO(ShopController::listOrders, "/api/shop/orders", drogon::Get);
    ADD_METHOD_TO(ShopController::listOrders, "/api/orders", drogon::Get);
    ADD_METHOD_TO(ShopController::listOrders, "/api/purchases", drogon::Get);
    ADD_METHOD_TO(ShopController::createOrder, "/api/shop/orders", drogon::Post);
    ADD_METHOD_TO(ShopController::createOrder, "/api/orders", drogon::Post);
    ADD_METHOD_TO(ShopController::createOrder, "/api/purchases", drogon::Post);
    METHOD_LIST_END

    void listProducts(
        const drogon::HttpRequestPtr &req,
        std::function<void(const drogon::HttpResponsePtr &)> &&callback) const {
        const std::string category = auth_utils::toLower(auth_utils::trim(req->getParameter("category")));
        auto db = drogon::app().getDbClient("default");
        auto cbPtr = std::make_shared<std::function<void(const drogon::HttpResponsePtr &)>>(std::move(callback));

        auto onResult = [cbPtr](const drogon::orm::Result &rows) {
            Json::Value list(Json::arrayValue);
            for (const auto &row : rows) {
                list.append(productRowToJson(row));
            }
            Json::Value body(Json::objectValue);
            body["ok"] = true;
            body["products"] = list;
            (*cbPtr)(auth_utils::makeJsonResponse(drogon::k200OK, body));
        };

        auto onError = [cbPtr](const drogon::orm::DrogonDbException &e) {
            (*cbPtr)(auth_utils::makeJsonError(
                drogon::k500InternalServerError,
                std::string("Database error: ") + e.base().what()));
        };

        if (!category.empty() && category != "all") {
            db->execSqlAsync(
                "SELECT id, slug, name, category, description, price_cents, currency, active, "
                "       metadata::text AS metadata, "
                "       to_char(created_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS created_at "
                "FROM products "
                "WHERE active = TRUE AND LOWER(category) = $1 "
                "ORDER BY id ASC",
                onResult,
                onError,
                category);
            return;
        }

        db->execSqlAsync(
            "SELECT id, slug, name, category, description, price_cents, currency, active, "
            "       metadata::text AS metadata, "
            "       to_char(created_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS created_at "
            "FROM products "
            "WHERE active = TRUE "
            "ORDER BY id ASC",
            onResult,
            onError);
    }

    void listOrders(
        const drogon::HttpRequestPtr &req,
        std::function<void(const drogon::HttpResponsePtr &)> &&callback) const {
        auto userIdOpt = auth_utils::requireAuthenticatedUserId(req, callback);
        if (!userIdOpt.has_value()) {
            return;
        }

        const int64_t userId = *userIdOpt;
        auto db = drogon::app().getDbClient("default");
        auto cbPtr = std::make_shared<std::function<void(const drogon::HttpResponsePtr &)>>(std::move(callback));

        db->execSqlAsync(
            "SELECT o.id AS order_id, o.status, o.total_cents, o.currency, "
            "       o.buyer_name, o.buyer_email, o.notes, "
            "       to_char(o.created_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS order_created_at, "
            "       oi.id AS item_id, oi.product_id, oi.product_slug, oi.product_name, "
            "       oi.quantity, oi.unit_price_cents, oi.line_total_cents "
            "FROM orders o "
            "LEFT JOIN order_items oi ON oi.order_id = o.id "
            "WHERE o.user_id = $1 "
            "ORDER BY o.id DESC, oi.id ASC "
            "LIMIT 500",
            [cbPtr](const drogon::orm::Result &rows) {
                std::vector<int64_t> orderOrder;
                std::map<int64_t, Json::Value> orderMap;

                for (const auto &row : rows) {
                    const int64_t oid = row["order_id"].as<int64_t>();
                    auto it = orderMap.find(oid);
                    if (it == orderMap.end()) {
                        Json::Value ord(Json::objectValue);
                        ord["id"] = static_cast<Json::Int64>(oid);
                        ord["status"] = row["status"].as<std::string>();
                        ord["total_cents"] = row["total_cents"].as<int>();
                        ord["currency"] = row["currency"].as<std::string>();
                        ord["buyer_name"] = row["buyer_name"].as<std::string>();
                        ord["buyer_email"] = row["buyer_email"].as<std::string>();
                        ord["notes"] = row["notes"].as<std::string>();
                        ord["created_at"] = row["order_created_at"].isNull() ? "" : row["order_created_at"].as<std::string>();
                        ord["items"] = Json::Value(Json::arrayValue);
                        orderOrder.push_back(oid);
                        it = orderMap.emplace(oid, std::move(ord)).first;
                    }

                    if (!row["item_id"].isNull()) {
                        Json::Value item(Json::objectValue);
                        item["id"] = static_cast<Json::Int64>(row["item_id"].as<int64_t>());
                        if (row["product_id"].isNull()) {
                            item["product_id"] = Json::nullValue;
                        } else {
                            item["product_id"] = static_cast<Json::Int64>(row["product_id"].as<int64_t>());
                        }
                        item["product_slug"] = row["product_slug"].as<std::string>();
                        item["product_name"] = row["product_name"].as<std::string>();
                        item["quantity"] = row["quantity"].as<int>();
                        item["unit_price_cents"] = row["unit_price_cents"].as<int>();
                        item["line_total_cents"] = row["line_total_cents"].as<int>();
                        it->second["items"].append(item);
                    }
                }

                Json::Value ordersJson(Json::arrayValue);
                for (int64_t oid : orderOrder) {
                    ordersJson.append(orderMap[oid]);
                }

                Json::Value body(Json::objectValue);
                body["ok"] = true;
                body["orders"] = ordersJson;
                (*cbPtr)(auth_utils::makeJsonResponse(drogon::k200OK, body));
            },
            [cbPtr](const drogon::orm::DrogonDbException &e) {
                (*cbPtr)(auth_utils::makeJsonError(
                    drogon::k500InternalServerError,
                    std::string("Database error: ") + e.base().what()));
            },
            userId);
    }

    void createOrder(
        const drogon::HttpRequestPtr &req,
        std::function<void(const drogon::HttpResponsePtr &)> &&callback) const {
        auto userIdOpt = auth_utils::requireAuthenticatedUserId(req, callback);
        if (!userIdOpt.has_value()) {
            return;
        }

        const Json::Value payload = auth_utils::extractRequestPayload(req);
        std::vector<RequestedItem> reqItems;
        std::string parseError;
        if (!parseRequestedItems(payload, reqItems, parseError)) {
            callback(auth_utils::makeJsonError(drogon::k400BadRequest, parseError));
            return;
        }

        const std::string notes = auth_utils::trim(payload.get("notes", "").asString());
        if (notes.size() > 500) {
            callback(auth_utils::makeJsonError(
                drogon::k400BadRequest,
                "Order notes must be 500 characters or fewer"));
            return;
        }

        const int64_t userId = *userIdOpt;
        auto db = drogon::app().getDbClient("default");
        auto cbPtr = std::make_shared<std::function<void(const drogon::HttpResponsePtr &)>>(std::move(callback));

        drogon::async_run([db, cbPtr, userId, reqItems = std::move(reqItems), notes]() -> drogon::Task<void> {
            std::shared_ptr<drogon::orm::Transaction> trans;
            try {
                trans = co_await db->newTransactionCoro();
                if (!trans) {
                    (*cbPtr)(auth_utils::makeJsonError(
                        drogon::k503ServiceUnavailable,
                        "Could not acquire database transaction"));
                    co_return;
                }

                const auto userRows = co_await trans->execSqlCoro(
                    "SELECT username, display_name, email FROM users WHERE id = $1 LIMIT 1",
                    userId);
                if (userRows.empty()) {
                    trans->rollback();
                    (*cbPtr)(auth_utils::makeJsonError(drogon::k401Unauthorized, "User account not found"));
                    co_return;
                }

                const std::string displayName = userRows[0]["display_name"].as<std::string>();
                const std::string username = userRows[0]["username"].as<std::string>();
                const std::string buyerName = displayName.empty() ? username : displayName;
                const std::string buyerEmail = userRows[0]["email"].as<std::string>();

                std::vector<ResolvedOrderItem> resolved;
                resolved.reserve(reqItems.size());
                int64_t totalCents64 = 0;
                std::string orderCurrency;

                for (const auto &reqItem : reqItems) {
                    const auto prodRows = co_await trans->execSqlCoro(
                        "SELECT id, slug, name, price_cents, currency "
                        "FROM products WHERE id = $1 AND active = TRUE LIMIT 1",
                        reqItem.productId);
                    if (prodRows.empty()) {
                        trans->rollback();
                        (*cbPtr)(auth_utils::makeJsonError(
                            drogon::k404NotFound,
                            "Product #" + std::to_string(reqItem.productId) + " is not available"));
                        co_return;
                    }

                    const auto &p = prodRows[0];
                    const int unitPrice = p["price_cents"].as<int>();
                    const std::string currency = p["currency"].as<std::string>();
                    if (orderCurrency.empty()) {
                        orderCurrency = currency;
                    } else if (orderCurrency != currency) {
                        trans->rollback();
                        (*cbPtr)(auth_utils::makeJsonError(
                            drogon::k400BadRequest,
                            "All items in an order must share the same currency"));
                        co_return;
                    }

                    const int64_t lineTotal64 = static_cast<int64_t>(unitPrice) * reqItem.quantity;
                    totalCents64 += lineTotal64;
                    if (totalCents64 > 2000000000LL) {
                        trans->rollback();
                        (*cbPtr)(auth_utils::makeJsonError(drogon::k400BadRequest, "Order total exceeds maximum allowed amount"));
                        co_return;
                    }

                    resolved.push_back(ResolvedOrderItem{
                        p["id"].as<int64_t>(),
                        p["slug"].as<std::string>(),
                        p["name"].as<std::string>(),
                        reqItem.quantity,
                        unitPrice,
                        static_cast<int>(lineTotal64),
                        currency
                    });
                }

                const int totalCents = static_cast<int>(totalCents64);
                const auto orderRes = co_await trans->execSqlCoro(
                    "INSERT INTO orders (user_id, buyer_name, buyer_email, status, total_cents, currency, notes) "
                    "VALUES ($1, $2, $3, 'completed', $4, $5, $6) "
                    "RETURNING id, to_char(created_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS created_at",
                    userId,
                    buyerName,
                    buyerEmail,
                    totalCents,
                    orderCurrency,
                    notes);
                if (orderRes.empty()) {
                    trans->rollback();
                    (*cbPtr)(auth_utils::makeJsonError(
                        drogon::k500InternalServerError,
                        "Order could not be created"));
                    co_return;
                }

                const int64_t orderId = orderRes[0]["id"].as<int64_t>();
                const std::string createdAt = orderRes[0]["created_at"].isNull()
                    ? ""
                    : orderRes[0]["created_at"].as<std::string>();

                Json::Value itemsJson(Json::arrayValue);
                for (const auto &item : resolved) {
                    const auto itemRes = co_await trans->execSqlCoro(
                        "INSERT INTO order_items "
                        "(order_id, product_id, product_slug, product_name, quantity, unit_price_cents, line_total_cents) "
                        "VALUES ($1, $2, $3, $4, $5, $6, $7) "
                        "RETURNING id",
                        orderId,
                        item.productId,
                        item.slug,
                        item.name,
                        item.quantity,
                        item.unitPriceCents,
                        item.lineTotalCents);

                    Json::Value itemJson(Json::objectValue);
                    itemJson["id"] = itemRes.empty()
                        ? Json::Int64(0)
                        : static_cast<Json::Int64>(itemRes[0]["id"].as<int64_t>());
                    itemJson["product_id"] = static_cast<Json::Int64>(item.productId);
                    itemJson["product_slug"] = item.slug;
                    itemJson["product_name"] = item.name;
                    itemJson["quantity"] = item.quantity;
                    itemJson["unit_price_cents"] = item.unitPriceCents;
                    itemJson["line_total_cents"] = item.lineTotalCents;
                    itemsJson.append(itemJson);
                }

                Json::Value orderJson(Json::objectValue);
                orderJson["id"] = static_cast<Json::Int64>(orderId);
                orderJson["status"] = "completed";
                orderJson["total_cents"] = totalCents;
                orderJson["currency"] = orderCurrency;
                orderJson["buyer_name"] = buyerName;
                orderJson["buyer_email"] = buyerEmail;
                orderJson["notes"] = notes;
                orderJson["created_at"] = createdAt;
                orderJson["items"] = itemsJson;

                Json::Value body(Json::objectValue);
                body["ok"] = true;
                body["message"] = "Order recorded";
                body["order"] = orderJson;

                trans->setCommitCallback([cbPtr, body](bool committed) {
                    if (!committed) {
                        (*cbPtr)(auth_utils::makeJsonError(
                            drogon::k500InternalServerError,
                            "Failed to commit purchase transaction"));
                        return;
                    }
                    (*cbPtr)(auth_utils::makeJsonResponse(drogon::k201Created, body));
                });
                trans.reset();
            } catch (const drogon::orm::DrogonDbException &e) {
                if (trans) {
                    trans->rollback();
                }
                (*cbPtr)(auth_utils::makeJsonError(
                    drogon::k500InternalServerError,
                    std::string("Database error: ") + e.base().what()));
            } catch (const std::exception &e) {
                if (trans) {
                    trans->rollback();
                }
                (*cbPtr)(auth_utils::makeJsonError(
                    drogon::k500InternalServerError,
                    std::string("Order failed: ") + e.what()));
            }
            co_return;
        });
    }
};
