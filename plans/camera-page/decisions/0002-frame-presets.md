# 0002 — One list of Frame presets for sessions and dark frames

Status: decided by the user 2026-12-06.

Settings › Camera's "Dark frames" section is renamed **Frame presets**. Its exposure x gain list (today's dark pairs,
`core/Darks` `darkPairsParse`/`darkPairsText`, default 10/20/30/40/50 s at x1/x2/x4) is the single list used by:

- the Imaging session's **Frame preset** picker (each entry "20 s x2", marked "· no dark yet" when its master dark is
  missing), plus the Auto x1 / x2 / x4 entries (decision 0001);
- **Create dark frames**, which makes the master dark of every preset that has none.

So every preset can have its dark, and editing the list changes both at once. Custom values stay in the session's
Advanced form (dark offered after the session). Shots (10/20) stay a separate picker.

Consequences: the session request names exposure and gain as before (the Link checks they are a preset only for the
dark box, not to refuse); a stored page choice that is no longer in the list falls back to the first preset.
