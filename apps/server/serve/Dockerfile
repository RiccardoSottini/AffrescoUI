# A server written in Lisp, in a container with no graphics (apps/server/README.md). Build from the repository's root:
#     docker build -f apps/server/serve/Dockerfile -t affrescoui-serve .
# What runs it is written from the app's infrastructure, and never by hand:
#     affrescoui infrastructure plan <app> container --write out && APP_FOLDER=<app> docker compose -f out/compose.yaml up
# A provider starts containers from an image that holds the app too, where nothing can be mounted:
#     FROM affrescoui-serve
#     COPY <app> /app

FROM ubuntu:24.04 AS build
# The server's modules need no window library and no fonts: a compiler, and libcurl's TLS
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates git cmake ninja-build clang-18 \
      libc6-dev libssl-dev \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /source
# How many files are compiled at once; as many as there are processors, unless it says
ARG JOBS=
COPY . .
RUN cmake --preset server -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++-18 -DCMAKE_C_COMPILER=clang-18 \
      -DAFFRESCOUI_BUILD_TESTS=OFF \
    && cmake --build build-server --target affrescoui_serve ${JOBS:+-j $JOBS} \
    && strip build-server/affrescoui_serve

FROM ubuntu:24.04
# tzdata: a job's hour is its zone's
RUN apt-get update && apt-get install -y --no-install-recommends libssl3 ca-certificates tzdata \
    && rm -rf /var/lib/apt/lists/* \
    && useradd --system --uid 10001 --no-create-home affresco && install -d -o affresco /data
COPY --from=build /source/build-server/affrescoui_serve /usr/local/bin/affrescoui_serve
USER affresco
VOLUME /data
EXPOSE 7420
STOPSIGNAL SIGTERM
ENTRYPOINT ["affrescoui_serve"]
# The folders are the container's own, and its network is where its proxy is: what the server asks a person to allow
CMD ["serve", "/app", "--infrastructure", "container", "--outside", "/data", "--outside", "/run/secrets", "--allow-remote"]
