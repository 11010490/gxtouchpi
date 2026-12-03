# Build environment for Buildroot 2025.02 LTS (also used for the bridge tests).
FROM debian:bookworm

RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
		bc binutils build-essential bzip2 ca-certificates cpio diffutils file \
		findutils git gzip libncurses-dev locales patch perl python3 rsync \
		sed tar unzip wget xz-utils \
		cmake ninja-build qt6-base-dev openssl \
	&& rm -rf /var/lib/apt/lists/* \
	&& sed -i 's/^# *\(en_US.UTF-8\)/\1/' /etc/locale.gen && locale-gen

ENV LANG=en_US.UTF-8 LC_ALL=en_US.UTF-8

# Builds run as the calling user (see scripts/build.sh), not as root.
