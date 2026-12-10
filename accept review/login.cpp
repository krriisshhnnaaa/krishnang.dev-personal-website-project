#include "auth_utils.hpp"

#include <drogon/HttpController.h>
#include <drogon/orm/DbClient.h>

#include <memory>
#include <string>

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
            "WHERE username_lower = ? OR (email_lower <> '' AND email_lower = ?) "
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
                    "UPDATE users SET last_login_at = CURRENT_TIMESTAMP WHERE id = ?",
                    [db, cbPtr, userId](const drogon::orm::Result &) {
                        db->execSqlAsync(
                            "SELECT id, username, display_name, email, created_at, last_login_at FROM users WHERE id = ?",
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
            "SELECT id, username, display_name, email, created_at, last_login_at FROM users WHERE id = ? LIMIT 1",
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
            "SELECT id, username, display_name, email, password_hash FROM users WHERE id = ? LIMIT 1",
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
                    "SELECT id FROM users WHERE id <> ? AND email_lower <> '' AND email_lower = ? LIMIT 1",
                    [db, cbPtr, session, userId, username, finalDisplayName, email, finalPasswordHash](
                        const drogon::orm::Result &dup) {
                        if (!dup.empty()) {
                            (*cbPtr)(auth_utils::makeJsonError(
                                drogon::k409Conflict,
                                "Email is already registered to another account"));
                            return;
                        }

                        db->execSqlAsync(
                            "UPDATE users SET display_name = ?, email = ?, email_lower = ?, password_hash = ? WHERE id = ?",
                            [db, cbPtr, session, userId, username, finalDisplayName, email](
                                const drogon::orm::Result &) {
                                auth_utils::setSessionUser(session, userId, username, finalDisplayName, email);

                                db->execSqlAsync(
                                    "SELECT id, username, display_name, email, created_at, last_login_at FROM users WHERE id = ? LIMIT 1",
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
};
