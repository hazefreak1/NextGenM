# NextGenM server as a container. Two kinds:
#
#   standard (everyone in one world, no scripts, nothing to download):
#     docker build -t nextgenm .
#     docker run -d --name nextgenm -p 27450:27450/udp nextgenm
#
#   modded (Lua resources and downloads, with the example resources):
#     docker build -t nextgenm-modded --build-arg NGM_MODE=modded .
#     docker run -d --name nextgenm -p 27450:27450/udp \
#       -v ./resources:/var/lib/nextgenm/resources nextgenm-modded
#
# Own config: -v ./server.toml:/etc/nextgenm/server.toml:ro
FROM rust:1-slim AS build
WORKDIR /src
COPY Cargo.toml Cargo.lock ./
COPY protocol protocol
COPY server server
COPY deploy deploy
RUN cargo build --release -p ngm-server

FROM debian:stable-slim
ARG NGM_MODE=standard
RUN useradd --system --no-create-home nextgenm \
 && mkdir -p /etc/nextgenm /var/lib/nextgenm/resources
COPY --from=build /src/target/release/ngm-server /usr/local/bin/ngm-server
COPY --from=build /src/deploy/resources /usr/share/nextgenm/resources
RUN if [ "$NGM_MODE" = "modded" ]; then \
      ngm-server --print-config-modded \
        | sed 's|^resources_dir.*|resources_dir = "/var/lib/nextgenm/resources"|' > /etc/nextgenm/server.toml \
      && cp -r /usr/share/nextgenm/resources/. /var/lib/nextgenm/resources/; \
    else \
      ngm-server --print-config > /etc/nextgenm/server.toml; \
    fi \
 && chown -R nextgenm /var/lib/nextgenm
USER nextgenm
WORKDIR /var/lib/nextgenm
# accounts, bans and the server key (keep them: -v nextgenm-data:/var/lib/nextgenm)
VOLUME /var/lib/nextgenm
EXPOSE 27450/udp
ENTRYPOINT ["ngm-server", "--config", "/etc/nextgenm/server.toml"]
