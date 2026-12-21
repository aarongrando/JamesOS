#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compare the rendered FX MOD RATE orbit to the active effect's measured DSP phase."""
import host_target
host_target.activate(host_target.target())
from hd_runner import main

if __name__ == '__main__':
    main('fx_mod_rate', __doc__)
