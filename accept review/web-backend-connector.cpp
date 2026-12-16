#include "auth_utils.hpp"

#include <drogon/HttpController.h>
#include <drogon/drogon.h>
#include <drogon/orm/DbClient.h>
#include <drogon/orm/DbConfig.h>

#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::string envOrDefault(const char *name, const std::string &fallback) {
    if (const char *val = std::getenv(name); val && *val) {
        return val;
    }
    return fallback;
}

std::string urlDecode(const std::string &in) {
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '%' && i + 2 < in.size() &&
            std::isxdigit(static_cast<unsigned char>(in[i + 1])) &&
            std::isxdigit(static_cast<unsigned char>(in[i + 2]))) {
            int hexVal = 0;
            std::istringstream iss(in.substr(i + 1, 2));
            iss >> std::hex >> hexVal;
            out.push_back(static_cast<char>(hexVal));
            i += 2;
        } else if (in[i] == '+') {
            out.push_back(' ');
        } else {
            out.push_back(in[i]);
        }
    }
    return out;
}

unsigned short parsePortOrDefault(const std::string &raw, unsigned short fallback) {
    if (raw.empty()) {
        return fallback;
    }
    try {
        int p = std::stoi(raw);
        if (p > 0 && p <= 65535) {
            return static_cast<unsigned short>(p);
        }
    } catch (...) {
    }
    return fallback;
}

drogon::orm::PostgresConfig resolvePostgresConfig() {
    drogon::orm::PostgresConfig cfg;
    cfg.host = envOrDefault("PGHOST", "127.0.0.1");
    cfg.port = parsePortOrDefault(envOrDefault("PGPORT", "5432"), 5432);
    cfg.databaseName = envOrDefault("PGDATABASE", "krishnang_dev");
    cfg.username = envOrDefault("PGUSER", envOrDefault("USER", "postgres"));
    cfg.password = envOrDefault("PGPASSWORD", "");
    cfg.connectionNumber = 4;
    if (const char *poolEnv = std::getenv("PG_POOL_SIZE"); poolEnv && *poolEnv) {
        try {
            int n = std::stoi(poolEnv);
            if (n >= 1 && n <= 32) {
                cfg.connectionNumber = static_cast<size_t>(n);
            }
        } catch (...) {
        }
    }
    cfg.name = "default";
    cfg.isFast = false;
    cfg.characterSet = "utf8";
    cfg.timeout = 5.0;
    cfg.autoBatch = false;
    cfg.reconnectInterval = 1.0;

    if (const char *sslEnv = std::getenv("PGSSLMODE"); sslEnv && *sslEnv) {
        cfg.connectOptions["sslmode"] = sslEnv;
    }

    const std::string dbUrl = envOrDefault("DATABASE_URL", "");
    if (!dbUrl.empty()) {
        std::string rest = dbUrl;
        const auto schemePos = rest.find("://");
        if (schemePos != std::string::npos) {
            rest = rest.substr(schemePos + 3);
        }

        const auto queryPos = rest.find('?');
        if (queryPos != std::string::npos) {
            const std::string query = rest.substr(queryPos + 1);
            rest = rest.substr(0, queryPos);
            std::istringstream qss(query);
            std::string pair;
            while (std::getline(qss, pair, '&')) {
                const auto eqPos = pair.find('=');
                if (eqPos != std::string::npos) {
                    const std::string key = urlDecode(pair.substr(0, eqPos));
                    const std::string val = urlDecode(pair.substr(eqPos + 1));
                    if (!key.empty()) {
                        cfg.connectOptions[key] = val;
                    }
                }
            }
        }

        const auto slashPos = rest.find('/');
        if (slashPos != std::string::npos) {
            const std::string dbName = urlDecode(rest.substr(slashPos + 1));
            if (!dbName.empty()) {
                cfg.databaseName = dbName;
            }
            rest = rest.substr(0, slashPos);
        }

        const auto atPos = rest.rfind('@');
        if (atPos != std::string::npos) {
            const std::string authPart = rest.substr(0, atPos);
            rest = rest.substr(atPos + 1);
            const auto colonPos = authPart.find(':');
            if (colonPos != std::string::npos) {
                cfg.username = urlDecode(authPart.substr(0, colonPos));
                cfg.password = urlDecode(authPart.substr(colonPos + 1));
            } else if (!authPart.empty()) {
                cfg.username = urlDecode(authPart);
            }
        }

        if (!rest.empty()) {
            if (rest.front() == '[') {
                const auto closeBracket = rest.find(']');
                if (closeBracket != std::string::npos) {
                    cfg.host = rest.substr(1, closeBracket - 1);
                    if (closeBracket + 1 < rest.size() && rest[closeBracket + 1] == ':') {
                        cfg.port = parsePortOrDefault(rest.substr(closeBracket + 2), cfg.port);
                    }
                }
            } else {
                const auto colonPos = rest.rfind(':');
                if (colonPos != std::string::npos) {
                    cfg.host = urlDecode(rest.substr(0, colonPos));
                    cfg.port = parsePortOrDefault(rest.substr(colonPos + 1), cfg.port);
                } else {
                    cfg.host = urlDecode(rest);
                }
            }
        }
    }

    return cfg;
}

void initializePostgresSchema(const drogon::orm::DbClientPtr &db) {
    static const std::vector<const char *> kSchemaStatements = {
        "CREATE TABLE IF NOT EXISTS users ("
        "  id BIGINT GENERATED BY DEFAULT AS IDENTITY PRIMARY KEY,"
        "  username TEXT NOT NULL,"
        "  username_lower TEXT NOT NULL UNIQUE,"
        "  display_name TEXT NOT NULL,"
        "  email TEXT NOT NULL DEFAULT '',"
        "  email_lower TEXT NOT NULL DEFAULT '',"
        "  password_hash TEXT NOT NULL,"
        "  created_at TIMESTAMPTZ NOT NULL DEFAULT NOW(),"
        "  last_login_at TIMESTAMPTZ"
        ")",
        "CREATE INDEX IF NOT EXISTS idx_users_email_lower ON users (email_lower)",
        "CREATE TABLE IF NOT EXISTS user_preferences ("
        "  user_id BIGINT PRIMARY KEY REFERENCES users (id) ON DELETE CASCADE,"
        "  page_style TEXT NOT NULL DEFAULT 'none',"
        "  apply_to_all BOOLEAN NOT NULL DEFAULT FALSE,"
        "  bg_filename TEXT NOT NULL DEFAULT '',"
        "  bg_mime TEXT NOT NULL DEFAULT '',"
        "  updated_at TIMESTAMPTZ NOT NULL DEFAULT NOW()"
        ")",
        "CREATE TABLE IF NOT EXISTS products ("
        "  id BIGINT GENERATED BY DEFAULT AS IDENTITY PRIMARY KEY,"
        "  slug TEXT NOT NULL UNIQUE,"
        "  name TEXT NOT NULL,"
        "  category TEXT NOT NULL DEFAULT 'tools',"
        "  description TEXT NOT NULL DEFAULT '',"
        "  price_cents INTEGER NOT NULL DEFAULT 0 CHECK (price_cents >= 0),"
        "  currency TEXT NOT NULL DEFAULT 'USD',"
        "  active BOOLEAN NOT NULL DEFAULT TRUE,"
        "  metadata JSONB NOT NULL DEFAULT '{}'::jsonb,"
        "  created_at TIMESTAMPTZ NOT NULL DEFAULT NOW(),"
        "  updated_at TIMESTAMPTZ NOT NULL DEFAULT NOW()"
        ")",
        "CREATE INDEX IF NOT EXISTS idx_products_category_active ON products (category, active)",
        "CREATE TABLE IF NOT EXISTS reviews ("
        "  id BIGINT GENERATED BY DEFAULT AS IDENTITY PRIMARY KEY,"
        "  user_id BIGINT REFERENCES users (id) ON DELETE SET NULL,"
        "  product_id BIGINT REFERENCES products (id) ON DELETE SET NULL,"
        "  name TEXT NOT NULL,"
        "  rating SMALLINT CHECK (rating IS NULL OR (rating BETWEEN 1 AND 5)),"
        "  content TEXT NOT NULL,"
        "  created_at TIMESTAMPTZ NOT NULL DEFAULT NOW()"
        ")",
        "CREATE INDEX IF NOT EXISTS idx_reviews_created_at ON reviews (created_at DESC, id DESC)",
        "CREATE INDEX IF NOT EXISTS idx_reviews_user_id ON reviews (user_id)",
        "CREATE INDEX IF NOT EXISTS idx_reviews_product_id ON reviews (product_id)",
        "CREATE TABLE IF NOT EXISTS orders ("
        "  id BIGINT GENERATED BY DEFAULT AS IDENTITY PRIMARY KEY,"
        "  user_id BIGINT REFERENCES users (id) ON DELETE SET NULL,"
        "  buyer_name TEXT NOT NULL DEFAULT '',"
        "  buyer_email TEXT NOT NULL DEFAULT '',"
        "  status TEXT NOT NULL DEFAULT 'completed',"
        "  total_cents INTEGER NOT NULL DEFAULT 0 CHECK (total_cents >= 0),"
        "  currency TEXT NOT NULL DEFAULT 'USD',"
        "  notes TEXT NOT NULL DEFAULT '',"
        "  created_at TIMESTAMPTZ NOT NULL DEFAULT NOW()"
        ")",
        "CREATE INDEX IF NOT EXISTS idx_orders_user_id_created ON orders (user_id, created_at DESC)",
        "CREATE TABLE IF NOT EXISTS order_items ("
        "  id BIGINT GENERATED BY DEFAULT AS IDENTITY PRIMARY KEY,"
        "  order_id BIGINT NOT NULL REFERENCES orders (id) ON DELETE CASCADE,"
        "  product_id BIGINT REFERENCES products (id) ON DELETE SET NULL,"
        "  product_slug TEXT NOT NULL DEFAULT '',"
        "  product_name TEXT NOT NULL,"
        "  quantity INTEGER NOT NULL DEFAULT 1 CHECK (quantity > 0),"
        "  unit_price_cents INTEGER NOT NULL DEFAULT 0 CHECK (unit_price_cents >= 0),"
        "  line_total_cents INTEGER NOT NULL DEFAULT 0 CHECK (line_total_cents >= 0),"
        "  created_at TIMESTAMPTZ NOT NULL DEFAULT NOW()"
        ")",
        "CREATE INDEX IF NOT EXISTS idx_order_items_order_id ON order_items (order_id)",
        "CREATE INDEX IF NOT EXISTS idx_order_items_product_id ON order_items (product_id)"
    };

    for (const char *sql : kSchemaStatements) {
        db->execSqlSync(sql);
    }
}

std::string resolveDocumentRoot() {
    if (const char *envRoot = std::getenv("APP_DOC_ROOT"); envRoot && *envRoot) {
        return envRoot;
    }

    const std::vector<fs::path> candidates = {
        fs::current_path(),
        fs::current_path() / "..",
        fs::current_path() / ".." / ".."
    };

    for (const auto &candidate : candidates) {
        std::error_code ec;
        if (fs::exists(candidate / "users" / "index.html", ec)) {
            return fs::weakly_canonical(candidate, ec).string();
        }
    }
    return fs::current_path().string();
}

std::string resolveUploadPath(const std::string &docRoot) {
    fs::path uploadDir = fs::path(docRoot) / "data" / "uploads";
    std::error_code ec;
    fs::create_directories(uploadDir / "backgrounds", ec);
    return uploadDir.string();
}

uint16_t resolvePort() {
    if (const char *envPort = std::getenv("PORT"); envPort && *envPort) {
        try {
            int p = std::stoi(envPort);
            if (p > 0 && p <= 65535) {
                return static_cast<uint16_t>(p);
            }
        } catch (...) {
        }
    }
    return 8080;
}

void attachCorsHeaders(const drogon::HttpRequestPtr &req, const drogon::HttpResponsePtr &resp) {
    const std::string origin = req->getHeader("origin");
    if (!origin.empty()) {
        resp->addHeader("Access-Control-Allow-Origin", origin);
        resp->addHeader("Vary", "Origin");
        resp->addHeader("Access-Control-Allow-Credentials", "true");
    } else {
        resp->addHeader("Access-Control-Allow-Origin", "*");
    }
    resp->addHeader("Access-Control-Allow-Methods", "GET, POST, DELETE, OPTIONS");
    resp->addHeader("Access-Control-Allow-Headers", "Content-Type, Authorization");
}

Json::Value reviewRowToJson(const drogon::orm::Row &row) {
    Json::Value item(Json::objectValue);
    item["id"] = static_cast<Json::Int64>(row["id"].as<int64_t>());
    if (row["user_id"].isNull()) {
        item["user_id"] = Json::nullValue;
    } else {
        item["user_id"] = static_cast<Json::Int64>(row["user_id"].as<int64_t>());
    }
    if (row["product_id"].isNull()) {
        item["product_id"] = Json::nullValue;
    } else {
        item["product_id"] = static_cast<Json::Int64>(row["product_id"].as<int64_t>());
    }
    item["product_name"] = row["product_name"].isNull() ? "" : row["product_name"].as<std::string>();
    item["product_slug"] = row["product_slug"].isNull() ? "" : row["product_slug"].as<std::string>();
    item["name"] = row["name"].as<std::string>();
    if (row["rating"].isNull()) {
        item["rating"] = Json::nullValue;
    } else {
        item["rating"] = row["rating"].as<int>();
    }
    item["content"] = row["content"].as<std::string>();
    item["timestamp"] = row["created_at"].isNull() ? "" : row["created_at"].as<std::string>();
    return item;
}

}  // namespace

class ConnectorController : public drogon::HttpController<ConnectorController> {
  public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(ConnectorController::health, "/api/health", drogon::Get);
    ADD_METHOD_TO(ConnectorController::listReviews, "/api/reviews", drogon::Get);
    ADD_METHOD_TO(ConnectorController::createReview, "/api/reviews", drogon::Post);
    ADD_METHOD_TO(ConnectorController::usersRedirect, "/users", drogon::Get);
    METHOD_LIST_END

    void usersRedirect(
        const drogon::HttpRequestPtr &,
        std::function<void(const drogon::HttpResponsePtr &)> &&callback) const {
        callback(drogon::HttpResponse::newRedirectionResponse("/users/"));
    }

    void health(
        const drogon::HttpRequestPtr &,
        std::function<void(const drogon::HttpResponsePtr &)> &&callback) const {
        auto db = drogon::app().getDbClient("default");
        auto cbPtr = std::make_shared<std::function<void(const drogon::HttpResponsePtr &)>>(std::move(callback));

        db->execSqlAsync(
            "SELECT 1",
            [cbPtr](const drogon::orm::Result &) {
                Json::Value body;
                body["ok"] = true;
                body["service"] = "krishnang-accept-review-drogon";
                body["database"] = "postgresql";
                (*cbPtr)(auth_utils::makeJsonResponse(drogon::k200OK, body));
            },
            [cbPtr](const drogon::orm::DrogonDbException &e) {
                Json::Value body;
                body["ok"] = false;
                body["service"] = "krishnang-accept-review-drogon";
                body["database"] = "postgresql";
                body["error"] = std::string("PostgreSQL unavailable: ") + e.base().what();
                (*cbPtr)(auth_utils::makeJsonResponse(drogon::k503ServiceUnavailable, body));
            });
    }

    void listReviews(
        const drogon::HttpRequestPtr &req,
        std::function<void(const drogon::HttpResponsePtr &)> &&callback) const {
        auto db = drogon::app().getDbClient("default");
        auto cbPtr = std::make_shared<std::function<void(const drogon::HttpResponsePtr &)>>(std::move(callback));

        const std::string mineParam = auth_utils::trim(req->getParameter("mine"));
        const std::string productParam = auth_utils::trim(req->getParameter("product_id"));

        if (mineParam == "1" || mineParam == "true") {
            auto userIdOpt = auth_utils::getSessionUserId(req);
            if (!userIdOpt.has_value()) {
                (*cbPtr)(auth_utils::makeJsonError(drogon::k401Unauthorized, "Not authenticated"));
                return;
            }
            db->execSqlAsync(
                "SELECT r.id, r.user_id, r.product_id, r.name, r.rating, r.content, "
                "       to_char(r.created_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS created_at, "
                "       p.name AS product_name, p.slug AS product_slug "
                "FROM reviews r "
                "LEFT JOIN products p ON p.id = r.product_id "
                "WHERE r.user_id = $1 "
                "ORDER BY r.id DESC LIMIT 100",
                [cbPtr](const drogon::orm::Result &rows) {
                    Json::Value list(Json::arrayValue);
                    for (const auto &row : rows) {
                        list.append(reviewRowToJson(row));
                    }
                    (*cbPtr)(auth_utils::makeJsonResponse(drogon::k200OK, list));
                },
                [cbPtr](const drogon::orm::DrogonDbException &e) {
                    (*cbPtr)(auth_utils::makeJsonError(
                        drogon::k500InternalServerError,
                        std::string("Database error: ") + e.base().what()));
                },
                *userIdOpt);
            return;
        }

        if (!productParam.empty()) {
            int64_t productId = 0;
            try {
                productId = std::stoll(productParam);
            } catch (...) {
                (*cbPtr)(auth_utils::makeJsonError(drogon::k400BadRequest, "Invalid product_id"));
                return;
            }
            if (productId <= 0) {
                (*cbPtr)(auth_utils::makeJsonError(drogon::k400BadRequest, "Invalid product_id"));
                return;
            }
            db->execSqlAsync(
                "SELECT r.id, r.user_id, r.product_id, r.name, r.rating, r.content, "
                "       to_char(r.created_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS created_at, "
                "       p.name AS product_name, p.slug AS product_slug "
                "FROM reviews r "
                "LEFT JOIN products p ON p.id = r.product_id "
                "WHERE r.product_id = $1 "
                "ORDER BY r.id DESC LIMIT 100",
                [cbPtr](const drogon::orm::Result &rows) {
                    Json::Value list(Json::arrayValue);
                    for (const auto &row : rows) {
                        list.append(reviewRowToJson(row));
                    }
                    (*cbPtr)(auth_utils::makeJsonResponse(drogon::k200OK, list));
                },
                [cbPtr](const drogon::orm::DrogonDbException &e) {
                    (*cbPtr)(auth_utils::makeJsonError(
                        drogon::k500InternalServerError,
                        std::string("Database error: ") + e.base().what()));
                },
                productId);
            return;
        }

        db->execSqlAsync(
            "SELECT r.id, r.user_id, r.product_id, r.name, r.rating, r.content, "
            "       to_char(r.created_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS created_at, "
            "       p.name AS product_name, p.slug AS product_slug "
            "FROM reviews r "
            "LEFT JOIN products p ON p.id = r.product_id "
            "ORDER BY r.id DESC LIMIT 100",
            [cbPtr](const drogon::orm::Result &rows) {
                Json::Value list(Json::arrayValue);
                for (const auto &row : rows) {
                    list.append(reviewRowToJson(row));
                }
                (*cbPtr)(auth_utils::makeJsonResponse(drogon::k200OK, list));
            },
            [cbPtr](const drogon::orm::DrogonDbException &e) {
                (*cbPtr)(auth_utils::makeJsonError(
                    drogon::k500InternalServerError,
                    std::string("Database error: ") + e.base().what()));
            });
    }

    void createReview(
        const drogon::HttpRequestPtr &req,
        std::function<void(const drogon::HttpResponsePtr &)> &&callback) const {
        const Json::Value payload = auth_utils::extractRequestPayload(req);
        std::string name = auth_utils::trim(payload.get("name", "").asString());
        const std::string content = auth_utils::trim(payload.get("content", "").asString());

        if (name.empty()) {
            if (auto session = req->session()) {
                if (auto display = session->getOptional<std::string>(auth_utils::kSessionDisplayName)) {
                    name = *display;
                } else if (auto user = session->getOptional<std::string>(auth_utils::kSessionUsername)) {
                    name = *user;
                }
            }
        }

        if (name.empty() || content.empty()) {
            callback(auth_utils::makeJsonError(
                drogon::k400BadRequest,
                "Both name and content are required"));
            return;
        }

        if (name.size() > 80 || content.size() > 2000) {
            callback(auth_utils::makeJsonError(
                drogon::k400BadRequest,
                "Review name or content exceeds allowed length"));
            return;
        }

        std::optional<int16_t> ratingOpt;
        if (payload.isMember("rating") && !payload["rating"].isNull()) {
            int ratingVal = 0;
            if (payload["rating"].isIntegral()) {
                ratingVal = payload["rating"].asInt();
            } else if (payload["rating"].isString()) {
                try {
                    ratingVal = std::stoi(payload["rating"].asString());
                } catch (...) {
                    ratingVal = 0;
                }
            }
            if (ratingVal < 1 || ratingVal > 5) {
                callback(auth_utils::makeJsonError(
                    drogon::k400BadRequest,
                    "Rating must be an integer between 1 and 5"));
                return;
            }
            ratingOpt = static_cast<int16_t>(ratingVal);
        }

        std::optional<int64_t> productIdOpt;
        if (payload.isMember("product_id") && !payload["product_id"].isNull()) {
            int64_t pid = 0;
            if (payload["product_id"].isIntegral()) {
                pid = payload["product_id"].asInt64();
            } else if (payload["product_id"].isString() && !payload["product_id"].asString().empty()) {
                try {
                    pid = std::stoll(payload["product_id"].asString());
                } catch (...) {
                    pid = -1;
                }
            }
            if (pid <= 0) {
                callback(auth_utils::makeJsonError(
                    drogon::k400BadRequest,
                    "Invalid product_id"));
                return;
            }
            productIdOpt = pid;
        }

        const std::optional<int64_t> userIdOpt = auth_utils::getSessionUserId(req);

        auto db = drogon::app().getDbClient("default");
        auto cbPtr = std::make_shared<std::function<void(const drogon::HttpResponsePtr &)>>(std::move(callback));

        auto insertReview = [db, cbPtr, userIdOpt, productIdOpt, name, ratingOpt, content]() {
            db->execSqlAsync(
                "INSERT INTO reviews (user_id, product_id, name, rating, content) "
                "VALUES ($1, $2, $3, $4, $5) "
                "RETURNING id, to_char(created_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS created_at",
                [cbPtr, userIdOpt, productIdOpt, name, ratingOpt, content](const drogon::orm::Result &res) {
                    if (res.empty()) {
                        (*cbPtr)(auth_utils::makeJsonError(
                            drogon::k500InternalServerError,
                            "Review saved but id was not returned"));
                        return;
                    }
                    Json::Value body(Json::objectValue);
                    body["ok"] = true;
                    body["id"] = static_cast<Json::Int64>(res[0]["id"].as<int64_t>());
                    body["user_id"] = userIdOpt ? Json::Value(static_cast<Json::Int64>(*userIdOpt)) : Json::nullValue;
                    body["product_id"] = productIdOpt ? Json::Value(static_cast<Json::Int64>(*productIdOpt)) : Json::nullValue;
                    body["name"] = name;
                    body["rating"] = ratingOpt ? Json::Value(*ratingOpt) : Json::nullValue;
                    body["content"] = content;
                    body["timestamp"] = res[0]["created_at"].as<std::string>();
                    (*cbPtr)(auth_utils::makeJsonResponse(drogon::k201Created, body));
                },
                [cbPtr](const drogon::orm::DrogonDbException &e) {
                    (*cbPtr)(auth_utils::makeJsonError(
                        drogon::k500InternalServerError,
                        std::string("Database error: ") + e.base().what()));
                },
                userIdOpt,
                productIdOpt,
                name,
                ratingOpt,
                content);
        };

        if (productIdOpt.has_value()) {
            db->execSqlAsync(
                "SELECT id FROM products WHERE id = $1 LIMIT 1",
                [cbPtr, insertReview](const drogon::orm::Result &rows) {
                    if (rows.empty()) {
                        (*cbPtr)(auth_utils::makeJsonError(drogon::k404NotFound, "Product not found"));
                        return;
                    }
                    insertReview();
                },
                [cbPtr](const drogon::orm::DrogonDbException &e) {
                    (*cbPtr)(auth_utils::makeJsonError(
                        drogon::k500InternalServerError,
                        std::string("Database error: ") + e.base().what()));
                },
                *productIdOpt);
            return;
        }

        insertReview();
    }
};

int main() {
    using namespace std::chrono_literals;

    const std::string docRoot = resolveDocumentRoot();
    const std::string uploadPath = resolveUploadPath(docRoot);
    const uint16_t port = resolvePort();
    const drogon::orm::PostgresConfig dbCfg = resolvePostgresConfig();

    drogon::app()
        .addListener("0.0.0.0", port)
        .setThreadNum(2)
        .setDocumentRoot(docRoot)
        .setUploadPath(uploadPath)
        .setClientMaxBodySize(16 * 1024 * 1024)
        .setHomePage("index.html")
        .enableSession(24h, drogon::Cookie::SameSite::kLax, "KRISHNANG_SID")
        .addDbClient(dbCfg)
        .registerBeginningAdvice([]() {
            try {
                auto db = drogon::app().getDbClient("default");
                initializePostgresSchema(db);
                std::cout << "PostgreSQL schema verified successfully." << std::endl;
            } catch (const std::exception &e) {
                std::cerr << "Warning: PostgreSQL schema initialization failed: "
                          << e.what() << std::endl;
            }
        })
        .registerSyncAdvice([](const drogon::HttpRequestPtr &req) -> drogon::HttpResponsePtr {
            if (req->method() == drogon::Options) {
                auto resp = drogon::HttpResponse::newHttpResponse();
                resp->setStatusCode(drogon::k204NoContent);
                attachCorsHeaders(req, resp);
                return resp;
            }
            return nullptr;
        })
        .registerPreSendingAdvice([](const drogon::HttpRequestPtr &req, const drogon::HttpResponsePtr &resp) {
            attachCorsHeaders(req, resp);
        });

    std::cout << "Starting Drogon backend on http://127.0.0.1:" << port << '\n'
              << "  Document root : " << docRoot << '\n'
              << "  Users UI      : http://127.0.0.1:" << port << "/users/\n"
              << "  Shop UI       : http://127.0.0.1:" << port << "/shop/shop.html\n"
              << "  PostgreSQL DB : " << dbCfg.host << ':' << dbCfg.port << '/' << dbCfg.databaseName << std::endl;

    drogon::app().run();
    return 0;
}
