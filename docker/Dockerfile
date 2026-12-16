# The launcher's build environment: the BlocksDS image plus the tools for the CJK fallback font,
# so a CI run does not download and install them every time. Rebuilt by .github/workflows/build-image.yml
# (when this folder changes, or by hand); the build workflows pull it from ghcr.io.
FROM skylyrac/blocksds:slim-v1.16.0
LABEL org.opencontainers.image.source="https://github.com/kylecug/longge-launcher"
RUN apt-get update \
 && apt-get -y --no-upgrade install python3 pcf2bdf xfonts-wqy \
 && rm -rf /var/lib/apt/lists/*
