# Contributing

Small and finished beats large and nearly.

Before a pull request:

1. `python tools/host.py test` passes.
2. If the picture changed, look at every image in `build/shots/`, then run `python tools/host.py golden` and include the new images. Reviewers look at pixels first.
3. If you touched `firmware/`, say what you tried on a real board, and what you did not.

What Utsyn tries to be, for when you are unsure:

- One line. New information competes for it, it does not get a place of its own.
- Movement means that something is happening outside, right now.
- Rather nothing than something old or guessed.
- Nothing that needs an account.

Never put a flash backup, a token or a Wi-Fi password in an issue. `status` from the USB console is safe to share. `scan` lists the networks around you, so leave the names out.
