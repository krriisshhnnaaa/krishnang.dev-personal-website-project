#!/bin/bash

echo "killing the server....sad"

mapfile -t PIDS < <(pgrep -f "[a]ccept_review_server")

if [ "${#PIDS[@]}" -eq 0 ]; then
    exit 0
fi

kill "${PIDS[@]}" 2>/dev/null || true

for _ in 1 2 3 4 5 6 7 8 9 10; do
    if ! pgrep -f "[a]ccept_review_server" >/dev/null 2>&1; then
        exit 0
    fi
    sleep 0.2
done

kill -9 "${PIDS[@]}" 2>/dev/null || true
