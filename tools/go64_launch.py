# SPDX-License-Identifier: GPL-3.0-or-later
"""Install the Commodore 64 command in an existing KoraCLI session."""

import kora


def install():
    if not any(name.lower() == "emulators" for name, _, _ in kora.assigns()):
        kora.assign("emulators", "sys:emulators")

    @kora.cmd.register
    def go64(*args):
        kora.run("emulators:c64/go64", *args, background=True, report=True)
