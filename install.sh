#!/bin/sh
# Installs newm for the current user, see --help. Everything is done by the installer of newm-next-core
dir=$(cd "$(dirname "$0")" && pwd)
core=${NEWM_CORE:-$dir/../newm-next-core}
if [ ! -x "$core/install.sh" ]; then
    echo "newm-next-core is expected next to this directory, or in \$NEWM_CORE" >&2
    exit 1
fi
exec "$core/install.sh" --frontend "$dir" "$@"
