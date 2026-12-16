#!/bin/bash
set -e

cd "$(dirname "$0")"

if [ -z "${DATABASE_URL:-}" ] && [ -d ".pgdata" ]; then
    PG_HOST="${PGHOST:-127.0.0.1}"
    PG_PORT="${PGPORT:-5432}"
    if ! pg_isready -h "$PG_HOST" -p "$PG_PORT" >/dev/null 2>&1; then
        echo "Starting local PostgreSQL cluster..."
        pg_ctl -D .pgdata -l .pgdata/postgres.log -o "-k /tmp -p $PG_PORT -h $PG_HOST" start
    fi
fi

echo "Bringing the server alive..."

if [ ! -x "./accept review/build/accept_review_server" ]; then
    cmake -B "accept review/build" -S "accept review" -DCMAKE_BUILD_TYPE=Release
    cmake --build "accept review/build" -j
fi

"./accept review/build/accept_review_server" &
SERVER_PID=$!

sleep 0.5
if ! kill -0 "$SERVER_PID" 2>/dev/null; then
    wait "$SERVER_PID"
    exit $?
fi

echo "THE SERVER IS ALIVE ! "
