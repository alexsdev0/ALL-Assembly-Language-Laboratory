# Security policy

ALL-loader is not a sandbox. Programs loaded by it run with the privileges and file descriptors of the invoking process. Never use it to execute untrusted binaries.

The ELF parsers validate the subset they consume, but the project has not undergone an independent security audit. For a suspected vulnerability, do not rely on the loader as a containment boundary. Please include a minimal reproducer and build/compiler information when reporting a defect through the project's issue tracker or private reporting channel, if one is available.
