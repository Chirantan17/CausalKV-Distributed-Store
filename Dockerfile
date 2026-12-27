FROM gcc:13-bookworm AS builder
RUN apt-get update && apt-get install -y --no-install-recommends cmake && rm -rf /var/lib/apt/lists/*
WORKDIR /app
COPY . .
RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j

FROM debian:bookworm-slim
WORKDIR /app
RUN mkdir -p /app/logs /app/snapshots
COPY --from=builder /app/build/kv_node /app/build/kv_client /app/build/bench_trace /app/
COPY scripts/ /app/scripts/
RUN chmod +x /app/scripts/*.sh
EXPOSE 9001 9002 9003 9004
ENTRYPOINT ["/app/kv_node"]

