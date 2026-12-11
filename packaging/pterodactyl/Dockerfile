# The image the VI:MP egg runs in: Pterodactyl's Rust yolk (Rust, gcc, git, tini) plus g++, which the
# server's Lua (CfxLua, compiled as C++) needs. Build it on each Wings node:
#   docker build -t ghcr.io/bcortezf/vimp-pterodactyl:latest packaging/pterodactyl
# Until that name is published, Wings cannot pull it and uses the copy built on the node.
FROM ghcr.io/ptero-eggs/yolks:rust_latest

USER root
RUN apt-get update \
 && apt-get install -y --no-install-recommends g++ \
 && rm -rf /var/lib/apt/lists/*
USER container
