FROM debian:trixie-slim AS build
RUN apt-get update && apt-get install -y --no-install-recommends cmake make g++ pkg-config liblua5.4-dev libcpp-httplib-dev && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY . .
RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --parallel 2
FROM debian:trixie-slim
RUN apt-get update && apt-get install -y --no-install-recommends liblua5.4-0 libcpp-httplib0.18 && rm -rf /var/lib/apt/lists/*
WORKDIR /app
COPY --from=build /src/build/skate3_dedicated /app/skate3_dedicated
COPY resources /app/resources
USER 65534:65534
ENTRYPOINT ["/app/skate3_dedicated"]
