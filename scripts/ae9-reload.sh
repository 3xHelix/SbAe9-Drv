#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 3xHelix
# ae9-reload.sh: the old name of ae-reload.sh (renamed in 0.15.1: the driver runs the
# AE-9, AE-7 and AE-5). Runs ae-reload.sh with the same arguments. Kept until
# 0.16.0 at the earliest: use ae-reload.sh.
exec "$(dirname "$(readlink -f "$0")")/ae-reload.sh" "$@"
