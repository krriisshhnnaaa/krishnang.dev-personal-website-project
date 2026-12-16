# Accept Review, Users Auth & Shop Backend (Drogon C++20 + PostgreSQL)

C++20 backend powered by **Drogon** and **PostgreSQL** providing authentication (`/api/auth/*`) for `/users/`, review persistence (`/api/reviews`) for `/forms/review.html`, and store catalog & purchase tracking (`/api/shop/products`, `/api/shop/orders`, `/api/purchases`) for `/shop/shop.html`.

## Files

- `web-backend-connector.cpp` — Drogon server bootstrap, PostgreSQL pool configuration, schema initialization (`registerBeginningAdvice`), CORS handling, `/api/health`, `/api/reviews`, and static serving of the site root.
- `login.cpp` — `POST /api/auth/login`, `POST /api/auth/logout`, `GET /api/auth/me`, `POST /api/auth/update`, `POST /api/auth/preferences`, and background upload/reset endpoints.
- `signup.cpp` — `POST /api/auth/signup` with OpenSSL PBKDF2-HMAC-SHA256 salted password hashing and `INSERT ... RETURNING id`.
- `shop.cpp` — `GET /api/shop/products`, `GET /api/shop/orders`, and transactional `POST /api/shop/orders` (aliases `/api/orders`, `/api/purchases`).
- `auth_utils.hpp` — Shared validation, PBKDF2 password hashing/verification, JSON formatting, and session helpers.
- `schema.sql` — Canonical PostgreSQL DDL (`users`, `user_preferences`, `products`, `reviews`, `orders`, `order_items`).

## Build & Run

```bash
cd "accept review"
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/accept_review_server
```

Then open:
- Login & account history: `http://127.0.0.1:8080/users/`
- Reviews page: `http://127.0.0.1:8080/forms/review.html`
- Shop page: `http://127.0.0.1:8080/shop/shop.html`

## Environment Variables (Optional)

- `PORT` — HTTP listening port (default: `8080`)
- `APP_DOC_ROOT` — Static website root path (auto-detected by default)
- `DATABASE_URL` — PostgreSQL connection URI (e.g. `postgresql://user:pass@127.0.0.1:5432/krishnang_dev?sslmode=require`)
- `PGHOST` — PostgreSQL host (default: `127.0.0.1`)
- `PGPORT` — PostgreSQL port (default: `5432`)
- `PGDATABASE` — PostgreSQL database name (default: `krishnang_dev`)
- `PGUSER` — PostgreSQL user (default: `$USER` or `postgres`)
- `PGPASSWORD` — PostgreSQL password (default: empty)
- `PGSSLMODE` — Optional PostgreSQL SSL mode (e.g. `require`)
- `PG_POOL_SIZE` — Drogon PostgreSQL connection pool size (default: `4`)
