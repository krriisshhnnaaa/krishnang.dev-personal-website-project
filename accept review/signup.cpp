#include "auth_utils.hpp"

#include <drogon/HttpController.h>
#include <drogon/orm/DbClient.h>

#include <memory>
#include <string>

class SignupController : public drogon::HttpController<SignupController> {
  public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(SignupController::signup, "/api/auth/signup", drogon::Post);
    ADD_METHOD_TO(SignupController::signup, "/api/signup", drogon::Post);
    METHOD_LIST_END

    void signup(
        const drogon::HttpRequestPtr &req,
        std::function<void(const drogon::HttpResponsePtr &)> &&callback) const {
        const Json::Value payload = auth_utils::extractRequestPayload(req);

        const std::string username = auth_utils::trim(payload.get("username", "").asString());
        const std::string password = payload.get("password", "").asString();
        const std::string email = auth_utils::toLower(auth_utils::trim(payload.get("email", "").asString()));
        std::string displayName = auth_utils::trim(payload.get("display_name", "").asString());
        if (displayName.empty()) {
            displayName = username;
        }

        if (!auth_utils::isValidUsername(username)) {
            callback(auth_utils::makeJsonError(
                drogon::k400BadRequest,
                "Username must be 3-32 characters using letters, numbers, '_', '-', or '.'"));
            return;
        }

        if (password.size() < 6 || password.size() > 128) {
            callback(auth_utils::makeJsonError(
                drogon::k400BadRequest,
                "Password must be between 6 and 128 characters"));
            return;
        }

        if (!auth_utils::isValidEmail(email)) {
            callback(auth_utils::makeJsonError(
                drogon::k400BadRequest,
                "Invalid email address format"));
            return;
        }

        if (displayName.size() > 64) {
            callback(auth_utils::makeJsonError(
                drogon::k400BadRequest,
                "Display name must be 64 characters or fewer"));
            return;
        }

        const std::string passwordHash = auth_utils::hashPassword(password);
        if (passwordHash.empty()) {
            callback(auth_utils::makeJsonError(
                drogon::k500InternalServerError,
                "Failed to hash password"));
            return;
        }

        auto db = drogon::app().getDbClient("default");
        auto cbPtr = std::make_shared<std::function<void(const drogon::HttpResponsePtr &)>>(std::move(callback));
        auto session = req->session();
        const std::string usernameLower = auth_utils::toLower(username);

        db->execSqlAsync(
            "SELECT id, username, email FROM users WHERE username_lower = $1 OR ($2 <> '' AND email_lower = $3) LIMIT 1",
            [db, cbPtr, session, username, usernameLower, displayName, email, passwordHash](
                const drogon::orm::Result &existing) {
                if (!existing.empty()) {
                    const std::string existingUser = auth_utils::toLower(existing[0]["username"].as<std::string>());
                    const std::string message = (existingUser == usernameLower)
                        ? "Username is already registered"
                        : "Email is already registered";
                    (*cbPtr)(auth_utils::makeJsonError(drogon::k409Conflict, message));
                    return;
                }

                db->execSqlAsync(
                    "INSERT INTO users (username, username_lower, display_name, email, email_lower, password_hash, last_login_at) "
                    "VALUES ($1, $2, $3, $4, $5, $6, NOW()) "
                    "RETURNING id",
                    [db, cbPtr, session, username, usernameLower, displayName, email](
                        const drogon::orm::Result &insertResult) {
                        if (insertResult.empty()) {
                            (*cbPtr)(auth_utils::makeJsonError(
                                drogon::k500InternalServerError,
                                "User created but id was not returned"));
                            return;
                        }
                        const int64_t newUserId = insertResult[0]["id"].as<int64_t>();
                        auth_utils::setSessionUser(session, newUserId, username, displayName, email);

                        db->execSqlAsync(
                            auth_utils::kSelectUserWithPrefsSql,
                            [cbPtr](const drogon::orm::Result &rows) {
                                if (rows.empty()) {
                                    (*cbPtr)(auth_utils::makeJsonError(
                                        drogon::k500InternalServerError,
                                        "User created but could not be loaded"));
                                    return;
                                }
                                Json::Value body;
                                body["ok"] = true;
                                body["message"] = "Account created";
                                body["user"] = auth_utils::userRowToJson(rows[0]);
                                (*cbPtr)(auth_utils::makeJsonResponse(drogon::k201Created, body));
                            },
                            [cbPtr](const drogon::orm::DrogonDbException &e) {
                                (*cbPtr)(auth_utils::makeJsonError(
                                    drogon::k500InternalServerError,
                                    std::string("Database query error: ") + e.base().what()));
                            },
                            newUserId);
                    },
                    [cbPtr](const drogon::orm::DrogonDbException &e) {
                        (*cbPtr)(auth_utils::makeJsonError(
                            drogon::k409Conflict,
                            std::string("Could not create account: ") + e.base().what()));
                    },
                    username,
                    usernameLower,
                    displayName,
                    email,
                    email,
                    passwordHash);
            },
            [cbPtr](const drogon::orm::DrogonDbException &e) {
                (*cbPtr)(auth_utils::makeJsonError(
                    drogon::k500InternalServerError,
                    std::string("Database error: ") + e.base().what()));
            },
            usernameLower,
            email,
            email);
    }
};
