#!/bin/sh
# No patches: this core has no upstream submodule. The vendored Z80 in
# cpu/ is a copied tree (see cpu/README.md); a change to it is recorded
# in cpu/LOCAL_CHANGES.md and proven by the CPU suites. This script is
# kept because build-package.sh runs it.
echo "no patches to apply"
