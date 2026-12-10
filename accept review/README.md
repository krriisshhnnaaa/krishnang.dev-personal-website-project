# Accept Review & Users Auth Backend (Drogon C++)

C++20 backend powered by **Drogon** and **SQLite3** providing authentication (`/api/auth/*`) for `/users/` and review persistence (`/api/reviews`) for `/forms/review.html`.

## Files

- `web-backend-connector.cpp` — Drogon server bootstrap, SQLite initialization, CORS handling, `/api/health`, `/api/reviews`, and static serving of the site root.
- `login.cpp` — `POST /api/auth/login`, `POST /api/auth/logout`, and `GET /api/auth/me`.
- `signup.cpp` — `POST /api/auth/signup` with OpenSSL PBKDF2-HMAC-SHA256 salted password hashing.
- `auth_utils.hpp` — Shared validation, PBKDF2 password hashing/verification, JSON formatting, and session helpers.

## Build & Run

```bash
cd "accept review"
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/accept_review_server
```

Then open:
- Login system: `http://127.0.0.1:8080/users/`
- Reviews page: `http://127.0.0.1:8080/forms/review.html`

## Environment Variables (Optional)

- `PORT` — HTTP listening port (default: `8080`)
- `APP_DOC_ROOT` — Static website root path (auto-detected by default)
- `APP_DB_PATH` — SQLite database file path (default: `data/app.db`)
