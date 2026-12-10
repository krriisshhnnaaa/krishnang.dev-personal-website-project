#pragma once

#include <drogon/HttpResponse.h>
#include <drogon/HttpRequest.h>
#include <drogon/Session.h>
#include <drogon/orm/Field.h>
#include <drogon/orm/Result.h>
#include <drogon/orm/Row.h>
#include <json/json.h>

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace auth_utils {

inline constexpr const char *kSessionUserId = "user_id";
inline constexpr const char *kSessionUsername = "username";
inline constexpr const char *kSessionDisplayName = "display_name";
inline constexpr const char *kSessionEmail = "email";

inline constexpr int kPbkdf2Iterations = 100000;
inline constexpr size_t kSaltBytes = 16;
inline constexpr size_t kHashBytes = 32;

inline std::string trim(const std::string &input) {
    size_t start = 0;
    while (start < input.size() && std::isspace(static_cast<unsigned char>(input[start]))) {
        ++start;
    }
    size_t end = input.size();
    while (end > start && std::isspace(static_cast<unsigned char>(input[end - 1]))) {
        --end;
    }
    return input.substr(start, end - start);
}

inline std::string toLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return s;
}

inline bool isValidUsername(const std::string &username) {
    if (username.size() < 3 || username.size() > 32) {
        return false;
    }
    for (unsigned char ch : username) {
        if (!(std::isalnum(ch) || ch == '_' || ch == '-' || ch == '.')) {
            return false;
        }
    }
    return true;
}

inline bool isValidEmail(const std::string &email) {
    if (email.empty()) {
        return true; // email is optional
    }
    if (email.size() > 120) {
        return false;
    }
    for (unsigned char ch : email) {
        if (std::isspace(ch)) {
            return false;
        }
    }
    auto atPos = email.find('@');
    if (atPos == std::string::npos || atPos == 0) {
        return false;
    }
    auto dotPos = email.find('.', atPos + 1);
    if (dotPos == std::string::npos || dotPos == atPos + 1 || dotPos + 1 >= email.size()) {
        return false;
    }
    return true;
}

inline std::string bytesToHex(const unsigned char *data, size_t len) {
    std::ostringstream oss;
    oss << std::hex << std::setfill('0');
    for (size_t i = 0; i < len; ++i) {
        oss << std::setw(2) << static_cast<unsigned int>(data[i]);
    }
    return oss.str();
}

inline bool hexToBytes(const std::string &hex, std::vector<unsigned char> &out) {
    if (hex.size() % 2 != 0) {
        return false;
    }
    out.clear();
    out.reserve(hex.size() / 2);
    for (size_t i = 0; i < hex.size(); i += 2) {
        unsigned int byte = 0;
        std::istringstream iss(hex.substr(i, 2));
        iss >> std::hex >> byte;
        if (iss.fail()) {
            return false;
        }
        out.push_back(static_cast<unsigned char>(byte));
    }
    return true;
}

inline std::string hashPassword(const std::string &password) {
    std::vector<unsigned char> salt(kSaltBytes);
    if (RAND_bytes(salt.data(), static_cast<int>(salt.size())) != 1) {
        return "";
    }

    std::vector<unsigned char> derived(kHashBytes);
    if (PKCS5_PBKDF2_HMAC(
            password.data(),
            static_cast<int>(password.size()),
            salt.data(),
            static_cast<int>(salt.size()),
            kPbkdf2Iterations,
            EVP_sha256(),
            static_cast<int>(derived.size()),
            derived.data()) != 1) {
        return "";
    }

    std::ostringstream oss;
    oss << "pbkdf2_sha256$" << kPbkdf2Iterations << "$"
        << bytesToHex(salt.data(), salt.size()) << "$"
        << bytesToHex(derived.data(), derived.size());
    return oss.str();
}

inline bool verifyPassword(const std::string &password, const std::string &stored) {
    std::vector<std::string> parts;
    std::istringstream iss(stored);
    std::string item;
    while (std::getline(iss, item, '$')) {
        parts.push_back(item);
    }
    if (parts.size() != 4 || parts[0] != "pbkdf2_sha256") {
        return false;
    }

    int iterations = 0;
    try {
        iterations = std::stoi(parts[1]);
    } catch (...) {
        return false;
    }
    if (iterations <= 0) {
        return false;
    }

    std::vector<unsigned char> salt;
    std::vector<unsigned char> expected;
    if (!hexToBytes(parts[2], salt) || !hexToBytes(parts[3], expected) || expected.empty()) {
        return false;
    }

    std::vector<unsigned char> actual(expected.size());
    if (PKCS5_PBKDF2_HMAC(
            password.data(),
            static_cast<int>(password.size()),
            salt.data(),
            static_cast<int>(salt.size()),
            iterations,
            EVP_sha256(),
            static_cast<int>(actual.size()),
            actual.data()) != 1) {
        return false;
    }

    return CRYPTO_memcmp(actual.data(), expected.data(), expected.size()) == 0;
}

inline drogon::HttpResponsePtr makeJsonResponse(drogon::HttpStatusCode code, const Json::Value &body) {
    auto resp = drogon::HttpResponse::newHttpJsonResponse(body);
    resp->setStatusCode(code);
    return resp;
}

inline drogon::HttpResponsePtr makeJsonError(drogon::HttpStatusCode code, const std::string &message) {
    Json::Value body;
    body["ok"] = false;
    body["error"] = message;
    return makeJsonResponse(code, body);
}

inline Json::Value extractRequestPayload(const drogon::HttpRequestPtr &req) {
    auto json = req->getJsonObject();
    if (json && json->isObject()) {
        return *json;
    }

    Json::Value fallback(Json::objectValue);
    for (const auto &kv : req->getParameters()) {
        fallback[kv.first] = kv.second;
    }
    return fallback;
}

inline Json::Value userRowToJson(const drogon::orm::Row &row) {
    Json::Value user(Json::objectValue);
    user["id"] = static_cast<Json::Int64>(row["id"].as<int64_t>());
    user["username"] = row["username"].as<std::string>();
    user["display_name"] = row["display_name"].as<std::string>();
    user["email"] = row["email"].as<std::string>();
    user["created_at"] = row["created_at"].as<std::string>();
    user["last_login_at"] = row["last_login_at"].isNull() ? "" : row["last_login_at"].as<std::string>();
    return user;
}

inline void setSessionUser(
    const drogon::SessionPtr &session,
    int64_t id,
    const std::string &username,
    const std::string &displayName,
    const std::string &email) {
    if (!session) {
        return;
    }
    session->clear();
    session->changeSessionIdToClient();
    session->insert(kSessionUserId, id);
    session->insert(kSessionUsername, username);
    session->insert(kSessionDisplayName, displayName);
    session->insert(kSessionEmail, email);
}

}  // namespace auth_utils
