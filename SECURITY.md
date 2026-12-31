# Security policy

Please do not open a public issue for a security problem. Report it privately at
<https://github.com/kfox/teensyrom-sound-host/security/advisories/new>, with the version, what an
attacker gains, and how to reproduce it.

Only the latest release is supported. This is a hobby project, so fixes come on a best-effort
schedule.

The host opens no network connection. What it reads from outside is the USB descriptors of the
device on its host port, the files on the SD card, and what the C64 writes to it.
