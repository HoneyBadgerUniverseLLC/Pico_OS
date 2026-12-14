FROM scratch
ARG VERSION
ARG REPOSITORY
LABEL org.opencontainers.image.title="Satchel/OS"
LABEL org.opencontainers.image.description="Satchel/OS RP2040 firmware output"
LABEL org.opencontainers.image.source="https://github.com/${REPOSITORY}"
LABEL org.opencontainers.image.licenses="MIT"
LABEL org.opencontainers.image.version="${VERSION}"
COPY picocalc/build/PicoOS.uf2 /PicoOS.uf2
