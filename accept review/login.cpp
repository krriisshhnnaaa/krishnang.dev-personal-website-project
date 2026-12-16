#include "auth_utils.hpp"

#include <drogon/drogon.h>
#include <drogon/HttpController.h>
#include <drogon/MultiPart.h>
#include <drogon/orm/DbClient.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>

namespace fs = std::filesystem;

namespace {

fs::path backgroundsDir() {
    fs::path dir = fs::path(drogon::app().getUploadPath()) / "backgrounds";
    std::error_code ec;
    fs::create_directories(dir, ec);
    return dir;
}

void removeBackgroundFileIfPresent(const std::string &bgFilename) {
    if (bgFilename.empty()) {
        return;
    }
    const fs::path safeName = fs::path(bgFilename).filename();
    if (safeName.empty()) {
        return;
    }
    std::error_code ec;
    fs::remove(backgroundsDir() / safeName, ec);
}

void sendPreferencesResponse(
    const drogon::orm::DbClientPtr &db,
    const std::shared_ptr<std::function<void(const drogon::HttpResponsePtr &)>> &cbPtr,
    int64_t userId,
    const std::string &message) {
    db->execSqlAsync(
        "SELECT page_style, apply_to_all, bg_filename, "
        "       to_char(updated_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS updated_at "
        "FROM user_preferences WHERE user_id = $1 LIMIT 1",
        [cbPtr, message](const drogon::orm::Result &rows) {
            Json::Value body(Json::objectValue);
            body["ok"] = true;
            body["message"] = message;
            body["preferences"] = rows.empty()
                ? auth_utils::defaultPreferencesJson()
                : auth_utils::preferencesRowToJson(rows[0]);
            (*cbPtr)(auth_utils::makeJsonResponse(drogon::k200OK, body));
        },
        [cbPtr](const drogon::orm::DrogonDbException &e) {
            (*cbPtr)(auth_utils::makeJsonError(
                drogon::k500InternalServerError,
                std::string("Database error: ") + e.base().what()));
        },
        userId);
}

}  // namespace

class LoginController : public drogon::HttpController<LoginController> {
  public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(LoginController::login, "/api/auth/login", drogon::Post);
    ADD_METHOD_TO(LoginController::login, "/api/login", drogon::Post);
    ADD_METHOD_TO(LoginController::logout, "/api/auth/logout", drogon::Post);
    ADD_METHOD_TO(LoginController::logout, "/api/logout", drogon::Post);
    ADD_METHOD_TO(LoginController::me, "/api/auth/me", drogon::Get);
    ADD_METHOD_TO(LoginController::me, "/api/me", drogon::Get);
    ADD_METHOD_TO(LoginController::updateProfile, "/api/auth/update", drogon::Post);
    ADD_METHOD_TO(LoginController::updatePreferences, "/api/auth/preferences", drogon::Post);
    ADD_METHOD_TO(LoginController::uploadBackground, "/api/auth/bg", drogon::Post);
    ADD_METHOD_TO(LoginController::getBackground, "/api/auth/bg", drogon::Get);
    ADD_METHOD_TO(LoginController::resetBackground, "/api/auth/bg", drogon::Delete);
    ADD_METHOD_TO(LoginController::resetBackground, "/api/auth/bg/reset", drogon::Post);
    METHOD_LIST_END

    void login(
        const drogon::HttpRequestPtr &req,
        std::function<void(const drogon::HttpResponsePtr &)> &&callback) const {
        const Json::Value payload = auth_utils::extractRequestPayload(req);

        std::string identifier = auth_utils::trim(payload.get("identifier", "").asString());
        if (identifier.empty()) {
            identifier = auth_utils::trim(payload.get("username", "").asString());
        }
        if (identifier.empty()) {
            identifier = auth_utils::trim(payload.get("email", "").asString());
        }
        const std::string password = payload.get("password", "").asString();

        if (identifier.empty() || password.empty()) {
            callback(auth_utils::makeJsonError(
                drogon::k400BadRequest,
                "Username/email and password are required"));
            return;
        }

        auto db = drogon::app().getDbClient("default");
        auto cbPtr = std::make_shared<std::function<void(const drogon::HttpResponsePtr &)>>(std::move(callback));
        auto session = req->session();
        const std::string identifierLower = auth_utils::toLower(identifier);

        db->execSqlAsync(
            "SELECT id, username, display_name, email, password_hash, created_at, last_login_at "
            "FROM users "
            "WHERE username_lower = $1 OR (email_lower <> '' AND email_lower = $2) "
            "LIMIT 1",
            [db, cbPtr, session, password](const drogon::orm::Result &rows) {
                if (rows.empty()) {
                    (*cbPtr)(auth_utils::makeJsonError(
                        drogon::k401Unauthorized,
                        "Invalid username or password"));
                    return;
                }

                const auto &row = rows[0];
                const std::string storedHash = row["password_hash"].as<std::string>();
                if (!auth_utils::verifyPassword(password, storedHash)) {
                    (*cbPtr)(auth_utils::makeJsonError(
                        drogon::k401Unauthorized,
                        "Invalid username or password"));
                    return;
                }

                const int64_t userId = row["id"].as<int64_t>();
                const std::string username = row["username"].as<std::string>();
                const std::string displayName = row["display_name"].as<std::string>();
                const std::string email = row["email"].as<std::string>();

                auth_utils::setSessionUser(session, userId, username, displayName, email);

                db->execSqlAsync(
                    "UPDATE users SET last_login_at = NOW() WHERE id = $1",
                    [db, cbPtr, userId](const drogon::orm::Result &) {
                        db->execSqlAsync(
                            auth_utils::kSelectUserWithPrefsSql,
                            [cbPtr](const drogon::orm::Result &updated) {
                                Json::Value body;
                                body["ok"] = true;
                                body["message"] = "Signed in";
                                if (!updated.empty()) {
                                    body["user"] = auth_utils::userRowToJson(updated[0]);
                                }
                                (*cbPtr)(auth_utils::makeJsonResponse(drogon::k200OK, body));
                            },
                            [cbPtr](const drogon::orm::DrogonDbException &e) {
                                (*cbPtr)(auth_utils::makeJsonError(
                                    drogon::k500InternalServerError,
                                    std::string("Database error: ") + e.base().what()));
                            },
                            userId);
                    },
                    [cbPtr](const drogon::orm::DrogonDbException &e) {
                        (*cbPtr)(auth_utils::makeJsonError(
                            drogon::k500InternalServerError,
                            std::string("Failed to update login timestamp: ") + e.base().what()));
                    },
                    userId);
            },
            [cbPtr](const drogon::orm::DrogonDbException &e) {
                (*cbPtr)(auth_utils::makeJsonError(
                    drogon::k500InternalServerError,
                    std::string("Database error: ") + e.base().what()));
            },
            identifierLower,
            identifierLower);
    }

    void logout(
        const drogon::HttpRequestPtr &req,
        std::function<void(const drogon::HttpResponsePtr &)> &&callback) const {
        if (auto session = req->session()) {
            session->clear();
            session->changeSessionIdToClient();
        }
        Json::Value body;
        body["ok"] = true;
        body["message"] = "Signed out";
        callback(auth_utils::makeJsonResponse(drogon::k200OK, body));
    }

    void me(
        const drogon::HttpRequestPtr &req,
        std::function<void(const drogon::HttpResponsePtr &)> &&callback) const {
        auto session = req->session();
        if (!session) {
            callback(auth_utils::makeJsonError(drogon::k401Unauthorized, "Not authenticated"));
            return;
        }

        auto userIdOpt = session->getOptional<int64_t>(auth_utils::kSessionUserId);
        if (!userIdOpt.has_value()) {
            callback(auth_utils::makeJsonError(drogon::k401Unauthorized, "Not authenticated"));
            return;
        }

        auto db = drogon::app().getDbClient("default");
        auto cbPtr = std::make_shared<std::function<void(const drogon::HttpResponsePtr &)>>(std::move(callback));

        db->execSqlAsync(
            auth_utils::kSelectUserWithPrefsSql,
            [cbPtr, session](const drogon::orm::Result &rows) {
                if (rows.empty()) {
                    session->clear();
                    (*cbPtr)(auth_utils::makeJsonError(drogon::k401Unauthorized, "Session expired"));
                    return;
                }
                Json::Value body;
                body["ok"] = true;
                body["authenticated"] = true;
                body["user"] = auth_utils::userRowToJson(rows[0]);
                (*cbPtr)(auth_utils::makeJsonResponse(drogon::k200OK, body));
            },
            [cbPtr](const drogon::orm::DrogonDbException &e) {
                (*cbPtr)(auth_utils::makeJsonError(
                    drogon::k500InternalServerError,
                    std::string("Database error: ") + e.base().what()));
            },
            *userIdOpt);
    }

    void updateProfile(
        const drogon::HttpRequestPtr &req,
        std::function<void(const drogon::HttpResponsePtr &)> &&callback) const {
        auto session = req->session();
        if (!session) {
            callback(auth_utils::makeJsonError(drogon::k401Unauthorized, "Not authenticated"));
            return;
        }

        auto userIdOpt = session->getOptional<int64_t>(auth_utils::kSessionUserId);
        if (!userIdOpt.has_value()) {
            callback(auth_utils::makeJsonError(drogon::k401Unauthorized, "Not authenticated"));
            return;
        }

        const Json::Value payload = auth_utils::extractRequestPayload(req);
        const std::string displayNameInput = auth_utils::trim(payload.get("display_name", "").asString());
        const std::string email = auth_utils::toLower(auth_utils::trim(payload.get("email", "").asString()));
        const std::string currentPassword = payload.get("current_password", "").asString();
        const std::string newPassword = payload.get("new_password", "").asString();

        if (!auth_utils::isValidEmail(email)) {
            callback(auth_utils::makeJsonError(
                drogon::k400BadRequest,
                "Invalid email address format"));
            return;
        }

        if (displayNameInput.size() > 64) {
            callback(auth_utils::makeJsonError(
                drogon::k400BadRequest,
                "Display name must be 64 characters or fewer"));
            return;
        }

        const bool changingPassword = !newPassword.empty();
        if (changingPassword) {
            if (currentPassword.empty()) {
                callback(auth_utils::makeJsonError(
                    drogon::k400BadRequest,
                    "Current password is required to set a new password"));
                return;
            }
            if (newPassword.size() < 6 || newPassword.size() > 128) {
                callback(auth_utils::makeJsonError(
                    drogon::k400BadRequest,
                    "New password must be between 6 and 128 characters"));
                return;
            }
        }

        const int64_t userId = *userIdOpt;
        auto db = drogon::app().getDbClient("default");
        auto cbPtr = std::make_shared<std::function<void(const drogon::HttpResponsePtr &)>>(std::move(callback));

        db->execSqlAsync(
            "SELECT id, username, display_name, email, password_hash FROM users WHERE id = $1 LIMIT 1",
            [db, cbPtr, session, userId, displayNameInput, email, currentPassword, newPassword, changingPassword](
                const drogon::orm::Result &rows) {
                if (rows.empty()) {
                    session->clear();
                    (*cbPtr)(auth_utils::makeJsonError(drogon::k401Unauthorized, "Session expired"));
                    return;
                }

                const auto &row = rows[0];
                const std::string username = row["username"].as<std::string>();
                const std::string existingPasswordHash = row["password_hash"].as<std::string>();
                const std::string finalDisplayName = displayNameInput.empty() ? username : displayNameInput;

                std::string finalPasswordHash = existingPasswordHash;
                if (changingPassword) {
                    if (!auth_utils::verifyPassword(currentPassword, existingPasswordHash)) {
                        (*cbPtr)(auth_utils::makeJsonError(
                            drogon::k401Unauthorized,
                            "Current password is incorrect"));
                        return;
                    }
                    finalPasswordHash = auth_utils::hashPassword(newPassword);
                    if (finalPasswordHash.empty()) {
                        (*cbPtr)(auth_utils::makeJsonError(
                            drogon::k500InternalServerError,
                            "Failed to hash new password"));
                        return;
                    }
                }

                db->execSqlAsync(
                    "SELECT id FROM users WHERE id <> $1 AND email_lower <> '' AND email_lower = $2 LIMIT 1",
                    [db, cbPtr, session, userId, username, finalDisplayName, email, finalPasswordHash](
                        const drogon::orm::Result &dup) {
                        if (!dup.empty()) {
                            (*cbPtr)(auth_utils::makeJsonError(
                                drogon::k409Conflict,
                                "Email is already registered to another account"));
                            return;
                        }

                        db->execSqlAsync(
                            "UPDATE users SET display_name = $1, email = $2, email_lower = $3, password_hash = $4 WHERE id = $5",
                            [db, cbPtr, session, userId, username, finalDisplayName, email](
                                const drogon::orm::Result &) {
                                auth_utils::setSessionUser(session, userId, username, finalDisplayName, email);

                                db->execSqlAsync(
                                    auth_utils::kSelectUserWithPrefsSql,
                                    [cbPtr](const drogon::orm::Result &updated) {
                                        Json::Value body;
                                        body["ok"] = true;
                                        body["message"] = "Profile updated";
                                        if (!updated.empty()) {
                                            body["user"] = auth_utils::userRowToJson(updated[0]);
                                        }
                                        (*cbPtr)(auth_utils::makeJsonResponse(drogon::k200OK, body));
                                    },
                                    [cbPtr](const drogon::orm::DrogonDbException &e) {
                                        (*cbPtr)(auth_utils::makeJsonError(
                                            drogon::k500InternalServerError,
                                            std::string("Database error: ") + e.base().what()));
                                    },
                                    userId);
                            },
                            [cbPtr](const drogon::orm::DrogonDbException &e) {
                                (*cbPtr)(auth_utils::makeJsonError(
                                    drogon::k500InternalServerError,
                                    std::string("Failed to update profile: ") + e.base().what()));
                            },
                            finalDisplayName,
                            email,
                            email,
                            finalPasswordHash,
                            userId);
                    },
                    [cbPtr](const drogon::orm::DrogonDbException &e) {
                        (*cbPtr)(auth_utils::makeJsonError(
                            drogon::k500InternalServerError,
                            std::string("Database error: ") + e.base().what()));
                    },
                    userId,
                    email);
            },
            [cbPtr](const drogon::orm::DrogonDbException &e) {
                (*cbPtr)(auth_utils::makeJsonError(
                    drogon::k500InternalServerError,
                    std::string("Database error: ") + e.base().what()));
            },
            userId);
    }

    void updatePreferences(
        const drogon::HttpRequestPtr &req,
        std::function<void(const drogon::HttpResponsePtr &)> &&callback) const {
        auto userIdOpt = auth_utils::requireAuthenticatedUserId(req, callback);
        if (!userIdOpt.has_value()) {
            return;
        }

        const Json::Value payload = auth_utils::extractRequestPayload(req);
        const std::string pageStyle = auth_utils::toLower(
            auth_utils::trim(payload.get("page_style", "none").asString()));
        const bool applyToAll = payload.get("apply_to_all", false).asBool();

        if (!auth_utils::isValidPageStyle(pageStyle)) {
            callback(auth_utils::makeJsonError(
                drogon::k400BadRequest,
                "Invalid page style. Allowed: none, snowdust, sakura-rain"));
            return;
        }

        const int64_t userId = *userIdOpt;
        auto db = drogon::app().getDbClient("default");
        auto cbPtr = std::make_shared<std::function<void(const drogon::HttpResponsePtr &)>>(std::move(callback));

        db->execSqlAsync(
            "INSERT INTO user_preferences (user_id, page_style, apply_to_all, updated_at) "
            "VALUES ($1, $2, $3, NOW()) "
            "ON CONFLICT (user_id) DO UPDATE SET "
            "  page_style = EXCLUDED.page_style, "
            "  apply_to_all = EXCLUDED.apply_to_all, "
            "  updated_at = NOW()",
            [db, cbPtr, userId](const drogon::orm::Result &) {
                sendPreferencesResponse(db, cbPtr, userId, "Preferences saved");
            },
            [cbPtr](const drogon::orm::DrogonDbException &e) {
                (*cbPtr)(auth_utils::makeJsonError(
                    drogon::k500InternalServerError,
                    std::string("Failed to save preferences: ") + e.base().what()));
            },
            userId,
            pageStyle,
            applyToAll);
    }

    void uploadBackground(
        const drogon::HttpRequestPtr &req,
        std::function<void(const drogon::HttpResponsePtr &)> &&callback) const {
        auto userIdOpt = auth_utils::requireAuthenticatedUserId(req, callback);
        if (!userIdOpt.has_value()) {
            return;
        }

        drogon::MultiPartParser parser;
        if (parser.parse(req) != 0 || parser.getFiles().empty()) {
            callback(auth_utils::makeJsonError(
                drogon::k400BadRequest,
                "Please upload a .jpg, .png, or .gif image file"));
            return;
        }

        const drogon::HttpFile *selectedFile = &parser.getFiles().front();
        for (const auto &f : parser.getFiles()) {
            if (f.getItemName() == "bg") {
                selectedFile = &f;
                break;
            }
        }

        const size_t fileLen = selectedFile->fileLength();
        if (fileLen == 0) {
            callback(auth_utils::makeJsonError(drogon::k400BadRequest, "Uploaded image is empty"));
            return;
        }
        if (fileLen > auth_utils::kMaxBgImageBytes) {
            callback(auth_utils::makeJsonError(
                drogon::k400BadRequest,
                "Background image must be 10 MB or smaller"));
            return;
        }

        const auto fmtOpt = auth_utils::detectImageFormat(selectedFile->fileData(), fileLen);
        if (!fmtOpt.has_value()) {
            callback(auth_utils::makeJsonError(
                drogon::k400BadRequest,
                "Unsupported image format. Allowed: .jpg, .png, .gif"));
            return;
        }

        const int64_t userId = *userIdOpt;
        const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        const std::string newFilename =
            "user_" + std::to_string(userId) + "_" + std::to_string(stamp) + fmtOpt->ext;
        const fs::path targetPath = backgroundsDir() / newFilename;

        {
            std::ofstream out(targetPath, std::ios::binary | std::ios::trunc);
            if (!out) {
                callback(auth_utils::makeJsonError(
                    drogon::k500InternalServerError,
                    "Failed to store uploaded background"));
                return;
            }
            out.write(selectedFile->fileData(), static_cast<std::streamsize>(fileLen));
            if (!out) {
                callback(auth_utils::makeJsonError(
                    drogon::k500InternalServerError,
                    "Failed while writing background file"));
                return;
            }
        }

        const std::string newMime = fmtOpt->mime;
        auto db = drogon::app().getDbClient("default");
        auto cbPtr = std::make_shared<std::function<void(const drogon::HttpResponsePtr &)>>(std::move(callback));

        db->execSqlAsync(
            "SELECT bg_filename FROM user_preferences WHERE user_id = $1 LIMIT 1",
            [db, cbPtr, userId, newFilename, newMime](const drogon::orm::Result &existing) {
                const std::string oldFilename = existing.empty() || existing[0]["bg_filename"].isNull()
                    ? ""
                    : existing[0]["bg_filename"].as<std::string>();

                db->execSqlAsync(
                    "INSERT INTO user_preferences (user_id, bg_filename, bg_mime, updated_at) "
                    "VALUES ($1, $2, $3, NOW()) "
                    "ON CONFLICT (user_id) DO UPDATE SET "
                    "  bg_filename = EXCLUDED.bg_filename, "
                    "  bg_mime = EXCLUDED.bg_mime, "
                    "  updated_at = NOW()",
                    [db, cbPtr, userId, oldFilename, newFilename](const drogon::orm::Result &) {
                        if (!oldFilename.empty() && oldFilename != newFilename) {
                            removeBackgroundFileIfPresent(oldFilename);
                        }
                        sendPreferencesResponse(db, cbPtr, userId, "Background updated");
                    },
                    [cbPtr, newFilename](const drogon::orm::DrogonDbException &e) {
                        removeBackgroundFileIfPresent(newFilename);
                        (*cbPtr)(auth_utils::makeJsonError(
                            drogon::k500InternalServerError,
                            std::string("Failed to save background metadata: ") + e.base().what()));
                    },
                    userId,
                    newFilename,
                    newMime);
            },
            [cbPtr, newFilename](const drogon::orm::DrogonDbException &e) {
                removeBackgroundFileIfPresent(newFilename);
                (*cbPtr)(auth_utils::makeJsonError(
                    drogon::k500InternalServerError,
                    std::string("Database error: ") + e.base().what()));
            },
            userId);
    }

    void getBackground(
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
            "SELECT bg_filename, bg_mime FROM user_preferences WHERE user_id = $1 LIMIT 1",
            [cbPtr, req](const drogon::orm::Result &rows) {
                if (rows.empty() || rows[0]["bg_filename"].isNull()) {
                    (*cbPtr)(auth_utils::makeJsonError(drogon::k404NotFound, "No custom background set"));
                    return;
                }
                const std::string filename = rows[0]["bg_filename"].as<std::string>();
                const std::string mime = rows[0]["bg_mime"].isNull() ? "" : rows[0]["bg_mime"].as<std::string>();
                if (filename.empty()) {
                    (*cbPtr)(auth_utils::makeJsonError(drogon::k404NotFound, "No custom background set"));
                    return;
                }

                const fs::path fullPath = backgroundsDir() / fs::path(filename).filename();
                std::error_code ec;
                if (!fs::exists(fullPath, ec) || !fs::is_regular_file(fullPath, ec)) {
                    (*cbPtr)(auth_utils::makeJsonError(drogon::k404NotFound, "Background file not found"));
                    return;
                }

                auto resp = drogon::HttpResponse::newFileResponse(
                    fullPath.string(),
                    "",
                    drogon::CT_NONE,
                    mime,
                    req);
                resp->addHeader("Cache-Control", "no-store");
                (*cbPtr)(resp);
            },
            [cbPtr](const drogon::orm::DrogonDbException &e) {
                (*cbPtr)(auth_utils::makeJsonError(
                    drogon::k500InternalServerError,
                    std::string("Database error: ") + e.base().what()));
            },
            userId);
    }

    void resetBackground(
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
            "SELECT bg_filename FROM user_preferences WHERE user_id = $1 LIMIT 1",
            [db, cbPtr, userId](const drogon::orm::Result &rows) {
                const std::string oldFilename = rows.empty() || rows[0]["bg_filename"].isNull()
                    ? ""
                    : rows[0]["bg_filename"].as<std::string>();

                db->execSqlAsync(
                    "INSERT INTO user_preferences (user_id, bg_filename, bg_mime, updated_at) "
                    "VALUES ($1, '', '', NOW()) "
                    "ON CONFLICT (user_id) DO UPDATE SET "
                    "  bg_filename = '', "
                    "  bg_mime = '', "
                    "  updated_at = NOW()",
                    [db, cbPtr, userId, oldFilename](const drogon::orm::Result &) {
                        removeBackgroundFileIfPresent(oldFilename);
                        sendPreferencesResponse(db, cbPtr, userId, "Background reset to default");
                    },
                    [cbPtr](const drogon::orm::DrogonDbException &e) {
                        (*cbPtr)(auth_utils::makeJsonError(
                            drogon::k500InternalServerError,
                            std::string("Failed to reset background: ") + e.base().what()));
                    },
                    userId);
            },
            [cbPtr](const drogon::orm::DrogonDbException &e) {
                (*cbPtr)(auth_utils::makeJsonError(
                    drogon::k500InternalServerError,
                    std::string("Database error: ") + e.base().what()));
            },
            userId);
    }
};
