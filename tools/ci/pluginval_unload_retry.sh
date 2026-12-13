#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Michi71
# pluginval_unload_retry.sh <pluginval command ...> -- runs pluginval and
# repeats the run (three attempts in all) when pluginval itself crashes while
# it deletes an instance of the plugin: after all tests have passed, or in
# "Open plugin (cold)" / "Open plugin (warm)" once the instance has opened.
#
# pluginval 1.0.4 is built with JUCE 8.0.3. On Linux its VST3 host can call an
# event callback of a plugin it has just deleted (fixed in JUCE on 2026-09-03,
# "VST3 Host: Fix an occasional crash when removing callbacks from the message
# loop during shutdown"). It strikes when the plugin has a message waiting at
# that moment; the timer inside AudioProcessorValueTreeState is enough, so no
# plugin can rule it out. About one run in twenty died that way.
#
# The same bug strikes when one of the two open tests deletes the instance it
# has just opened (seen 2026-12-13: SIGSEGV three seconds after "Time taken to
# open plugin (cold)", the rerun passed).
#
# Only those cases are repeated: the run ended with SIGSEGV, no test failed,
# and every test that was started has finished, or the one still running is
# an open test whose instance had opened. A crash anywhere else, a failed test
# and every other exit code end the job at once, as before.
set -u

attempts=3
log="$(mktemp)"
trap 'rm -f "$log"' EXIT

# True when the log shows no failure, and no test that was started and not
# finished, or only an open test whose instance had opened: what is left of a
# run that died while an instance of the plugin was deleted.
crashed_while_deleting() {
    if grep -qE '^!!! Test |FAILED' "$1"; then return 1; fi
    awk '/^Starting tests in: /                        { started = 1; open = 1; opened = 0
                                                         closing = ($0 ~ /\/ Open plugin \((cold|warm)\)/) }
         /^Time taken to open plugin \((cold|warm)\): / { opened = 1 }
         /^Time taken to run test: |^Completed tests in / { open = 0 }
         END { exit !(started && (!open || (closing && opened))) }' "$1"
}

attempt=1
while :; do
    "$@" 2>&1 | tee "$log"
    status=${PIPESTATUS[0]}
    if [ "$status" -ne 139 ] || [ "$attempt" -ge "$attempts" ] || ! crashed_while_deleting "$log"; then
        exit "$status"
    fi
    echo "::warning title=pluginval crashed while deleting the plugin::Attempt $attempt of $attempts: no test had failed, then pluginval 1.0.4 crashed while it deleted an instance (host bug fixed in JUCE on 2026-09-03). Running it again."
    attempt=$((attempt + 1))
done
