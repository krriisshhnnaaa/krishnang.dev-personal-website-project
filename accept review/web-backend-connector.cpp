#include "auth_utils.hpp"

#include <drogon/drogon.h>
#include <drogon/HttpController.h>
#include <drogon/orm/DbClient.h>
#include <drogon/orm/DbConfig.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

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

std::string resolveDatabasePath(const std::string &docRoot) {
    if (const char *envDb = std::getenv("APP_DB_PATH"); envDb && *envDb) {
        fs::path dbPath(envDb);
        if (dbPath.has_parent_path()) {
            std::error_code ec;
            fs::create_directories(dbPath.parent_path(), ec);
        }
        return dbPath.string();
    }

    fs::path dataDir = fs::path(docRoot) / "data";
    std::error_code ec;
    fs::create_directories(dataDir, ec);
    return (dataDir / "app.db").string();
}

std::string resolveUploadPath(const std::string &docRoot) {
    fs::path uploadDir = fs::path(docRoot) / "data" / "uploads";
    std::error_code ec;
    fs::create_directories(uploadDir, ec);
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
    resp->addHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
    resp->addHeader("Access-Control-Allow-Headers", "Content-Type, Authorization");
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
        Json::Value body;
        body["ok"] = true;
        body["service"] = "krishnang-accept-review-drogon";
        body["database"] = "sqlite3";
        callback(auth_utils::makeJsonResponse(drogon::k200OK, body));
    }

    void listReviews(
        const drogon::HttpRequestPtr &,
        std::function<void(const drogon::HttpResponsePtr &)> &&callback) const {
        auto db = drogon::app().getDbClient("default");
        auto cbPtr = std::make_shared<std::function<void(const drogon::HttpResponsePtr &)>>(std::move(callback));

        db->execSqlAsync(
            "SELECT id, name, content, created_at FROM reviews ORDER BY id DESC LIMIT 100",
            [cbPtr](const drogon::orm::Result &rows) {
                Json::Value list(Json::arrayValue);
                for (const auto &row : rows) {
                    Json::Value item(Json::objectValue);
                    item["id"] = static_cast<Json::Int64>(row["id"].as<int64_t>());
                    item["name"] = row["name"].as<std::string>();
                    item["content"] = row["content"].as<std::string>();
                    item["timestamp"] = row["created_at"].as<std::string>();
                    list.append(item);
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

        int64_t userId = 0;
        if (auto session = req->session()) {
            if (auto uid = session->getOptional<int64_t>(auth_utils::kSessionUserId)) {
                userId = *uid;
            }
        }

        auto db = drogon::app().getDbClient("default");
        auto cbPtr = std::make_shared<std::function<void(const drogon::HttpResponsePtr &)>>(std::move(callback));

        db->execSqlAsync(
            "INSERT INTO reviews (user_id, name, content) VALUES (?, ?, ?)",
            [cbPtr, name, content](const drogon::orm::Result &res) {
                Json::Value body(Json::objectValue);
                body["ok"] = true;
                body["id"] = static_cast<Json::Int64>(res.insertId());
                body["name"] = name;
                body["content"] = content;
                (*cbPtr)(auth_utils::makeJsonResponse(drogon::k201Created, body));
            },
            [cbPtr](const drogon::orm::DrogonDbException &e) {
                (*cbPtr)(auth_utils::makeJsonError(
                    drogon::k500InternalServerError,
                    std::string("Database error: ") + e.base().what()));
            },
            userId,
            name,
            content);
    }
};

int main() {
    using namespace std::chrono_literals;

    const std::string docRoot = resolveDocumentRoot();
    const std::string dbPath = resolveDatabasePath(docRoot);
    const std::string uploadPath = resolveUploadPath(docRoot);
    const uint16_t port = resolvePort();

    drogon::orm::Sqlite3Config dbCfg;
    dbCfg.connectionNumber = 1;
    dbCfg.filename = dbPath;
    dbCfg.name = "default";
    dbCfg.timeout = 5.0;
    dbCfg.initializationQueries = {
        "PRAGMA journal_mode=WAL;",
        "PRAGMA busy_timeout=5000;",
        "CREATE TABLE IF NOT EXISTS users ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  username TEXT NOT NULL,"
        "  username_lower TEXT NOT NULL UNIQUE,"
        "  display_name TEXT NOT NULL,"
        "  email TEXT NOT NULL DEFAULT '',"
        "  email_lower TEXT NOT NULL DEFAULT '',"
        "  password_hash TEXT NOT NULL,"
        "  created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
        "  last_login_at TEXT"
        ");",
        "CREATE INDEX IF NOT EXISTS idx_users_email_lower ON users(email_lower);",
        "CREATE TABLE IF NOT EXISTS reviews ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  user_id INTEGER NOT NULL DEFAULT 0,"
        "  name TEXT NOT NULL,"
        "  content TEXT NOT NULL,"
        "  created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP"
        ");"
    };

    drogon::app()
        .addListener("0.0.0.0", port)
        .setThreadNum(2)
        .setDocumentRoot(docRoot)
        .setUploadPath(uploadPath)
        .setHomePage("index.html")
        .enableSession(24h, drogon::Cookie::SameSite::kLax, "KRISHNANG_SID")
        .addDbClient(dbCfg)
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
              << "  SQLite DB     : " << dbPath << std::endl;

    drogon::app().run();
    return 0;
}
