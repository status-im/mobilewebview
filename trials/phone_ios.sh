#!/bin/bash
# Starts the test-app in the booted simulator and lives as long as it does.
export SIMCTL_CHILD_MWV_AGENT_PORT="$MWV_AGENT_PORT" SIMCTL_CHILD_QT_FORCE_STDERR_LOGGING=1
exec xcrun simctl launch --console-pty --terminate-running-process booted "$PHONE_APP"
