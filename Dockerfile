ARG BASE_IMAGE=naim/base-runtime:dev
FROM ${BASE_IMAGE}
LABEL com.naim.canonical-skills-format="rocksdb-v1"
ARG NAIM_ARTIFACT_OS=linux
ARG NAIM_ARTIFACT_ARCH=x64
ARG NAIM_RUNTIME_BACKEND=cpu
ARG NAIM_HUGGING_FACE_CLIENT_VERSION=1.26.0

SHELL ["/bin/bash", "-o", "pipefail", "-c"]

# One image has the packages of all roles of a node.
# ROCm: AMD SMI (GPU telemetry) loads libdrm_amdgpu at run time.
RUN apt-get update \
    && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      bash \
      ca-certificates \
      curl \
      docker.io \
      e2fsprogs \
      iproute2 \
      libarchive13t64 \
      libssl3t64 \
      nftables \
      openssh-client \
      python3-venv \
      tini \
      util-linux \
    && if [ "${NAIM_RUNTIME_BACKEND}" = vulkan ]; then \
         DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends libvulkan1 mesa-vulkan-drivers; \
       fi \
    && if [ "${NAIM_RUNTIME_BACKEND}" = rocm ]; then \
         DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends libdrm-amdgpu1; \
       fi \
    && (DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends docker-compose-v2 \
        || DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends docker-compose-plugin) \
    && rm -rf /var/lib/apt/lists/*

COPY runtime/common/install-huggingface-client.sh /tmp/install-huggingface-client.sh
RUN sh /tmp/install-huggingface-client.sh /opt/naim/huggingface "${NAIM_HUGGING_FACE_CLIENT_VERSION}" \
    && rm /tmp/install-huggingface-client.sh
ENV NAIM_HF_CLI_PATH=/opt/naim/huggingface/bin/hf
ENV HF_HOME=/naim/state/huggingface

COPY runtime/common/skills/ /runtime/mcp/skills/
RUN python3 -c "import pathlib,zipfile; root=pathlib.Path('/runtime/mcp/skills'); z=zipfile.ZipFile('/runtime/mcp/naim-mcp.zip','w',zipfile.ZIP_DEFLATED); [z.write(p,p.relative_to(root)) for p in sorted(root.rglob('*')) if p.is_file()]; z.close()"

COPY runtime/common/hugging_face_auth.py /runtime/common/hugging_face_auth.py

# The agent runs these helpers only when root owns them and group and others
# cannot write them. Set the mode here: the CI checkout can be group-writable.
COPY --chmod=0644 scripts/naim-runtime-network.py /usr/lib/naim/security/runtime-network.py
COPY --chmod=0644 scripts/naim-skill-runner-cgroup.py /usr/lib/naim/security/skill-runner-cgroup.py
# Docker Compose reads the seccomp profile of the skill runner in this container.
COPY --chmod=0644 scripts/security/naim-skill-runner.seccomp.json /etc/naim/security/naim-skill-runner.seccomp.json

# The release of the Web UI reads the routes of the controller from this file.
COPY --chmod=0644 contracts/naim-contracts.json /usr/share/naim/naim-contracts.json

COPY build/${NAIM_ARTIFACT_OS}/${NAIM_ARTIFACT_ARCH}/runtime-libs/ /runtime/bin/runtime-libs/
COPY build/${NAIM_ARTIFACT_OS}/${NAIM_ARTIFACT_ARCH}/naim-cli /runtime/bin/naim-cli

RUN chmod +x /runtime/bin/naim-cli \
    && mkdir -p /naim/state /naim/artifacts /naim/runtime /naim/storage

WORKDIR /naim

EXPOSE 18080 18082

ENTRYPOINT ["/usr/bin/tini", "--", "/runtime/bin/naim-cli"]
# The container must name its role, for example "serve" or "node run".
CMD ["--help"]
