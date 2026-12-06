# Grok voice connection checks and automatic recovery

Checked on 2026-10-25.

## Scope

The request was to check the real voice connection and reconnect automatically after a failure, so recovery does not depend on doing it by hand. This check covers a failed voice start, a closed connection, a connection that stops answering, and a stalled reply. Signing out of macOS or signing back in is outside this acceptance pass.

Every 30 seconds the gateway sends an empty `session.update` on the existing voice WebSocket and waits for a new `session.updated`. It does not open a test conversation or play a sound. That reply is defined by the [xAI voice protocol](https://docs.x.ai/developers/rest-api-reference/inference/voice). This pass also confirmed that the current service accepts an empty update.

After a failure the gateway drops leftover audio, then fetches fresh temporary credentials and connects again. Retries back off, up to 30 seconds. The original question and desktop tasks are not sent again. A closed connection starts recovery immediately. A connection that is still open but not answering is recovered by the periodic check. A tool call that is still running is not treated as an ordinary stalled reply.

`/debug/voice-health` returns HTTP 200 when voice is connected, and HTTP 503 while connecting, recovering, or unavailable. Login errors keep a fixed category only. They do not print credentials or the server's raw text. `action_required` means the account needs attention. Automatic retry cannot sign the user in again or adapt to an internal interface that has changed.

## Regression checks

`gateway/tests/test_gbot_voice_recovery.py` was added. The tests run through real HTTP, WebSocket, the voice proxy, and Opus encoding. A local test server stands in for the upstream service.

- After the first credential request fails, the proxy connects on its own once the upstream recovers. The robot does not have to reconnect.
- If HTTP and the WebSocket stay open but the server never confirms the session, the state is unavailable.
- When the server stops answering checks, the old connection is replaced and the new one can emit speech again.
- A closed connection recovers automatically. An explicit stop does not retry.
- Before recovery, a stop-playback message is sent so the device leaves the speaking state.
- A dead login is marked as an account that needs attention, without exposing private server fields. The flag clears after the account recovers.
- A stalled reply reconnects without resending the original request. A call that was waiting on the old playback returns failure promptly.

In those tests, the initial failure, the stalled reply, the stop-playback message, and the end of the old call each failed before the matching fix and passed after it.

Related voice, gateway-status, HTTP, and documentation checks: 193 passed. The installed environment kept its existing session-recovery code and also passed 89 related compatibility checks. Python static checks and a whitespace diff check passed.

## Real upstream check

`gateway/scripts/probe_gbot_voice_recovery.py` opens its own test connection to the real Grok upstream. The test server only pretends the local login bridge is briefly unavailable. It does not fake a successful voice reply.

1. After the first request failed, forwarding was turned on. The proxy connected on its own and produced and received 32 audio frames.
2. After that test voice connection was closed on purpose, the proxy reconnected on its own and produced and received 43 audio frames.
3. The test saw 2 recovery attempts. The final voice state was connected, the silent check succeeded, the microphone was not read, and the robot's call was not interrupted.

Those frame counts only confirm that audio was actually produced. They are not a performance figure. Decoded audio stayed in a local verification directory. No account data or recording was uploaded.

## Check on the installed machine

The change was wired into the real Python gateway. Other local changes were kept, and a backup was saved. After the gateway restarted, the robot reconnected, the real health endpoint returned HTTP 200, and the periodic-check success count increased. A prompt was generated through the device voice API and audio frames were sent to the robot.

This program check confirmed the device connection and the audio send. It did not ask anyone to confirm how it sounded. If the voice internal interface stops being compatible later, the adapter still has to change. This pass does not claim to repair an arbitrary upstream change by itself.

## Review

Standards: reviewed in the same session. Nothing blocked delivery. Recovery logic stays in the Grok voice proxy. The shared Gemini change only cancels a wait on old playback. The new script keeps the MIT header and adds no dependency.

Spec: reviewed in the same session. The automatic check and the recovery path both ran, including audio coming out again after a failure. The limits around login, internal-interface changes, and how it sounds in the room are stated above. Accepted for that scope.
