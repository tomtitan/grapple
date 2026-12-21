# Security Policy

Grapple is a hobby project developed in my spare time. I take security seriously, but I can only handle reports on a
best-effort basis.

## Supported versions

Only the latest released version of Grapple receives security fixes (currently 1.0.x). Please check that the problem
still occurs in the latest release before reporting it. The version is shown under *Help → About Grapple*.

## Reporting a vulnerability

**Please do not report security vulnerabilities in public GitHub issues.**

Use GitHub's private vulnerability reporting instead:

1. Open the [Security tab](https://github.com/tomtitan/grapple/security) of the repository.
2. Click **Report a vulnerability**.
3. Describe the problem.

A helpful report includes:

- Grapple version and Windows version (e.g. Windows 11 24H2)
- A description of the vulnerability and its impact
- Steps to reproduce, or a proof of concept
- Any suggested fix, if you have one

## What to expect

- I will try to acknowledge your report within 14 days.
- I will keep you informed about the progress and tell you when the problem is fixed.
- Fixes are released as a new version of Grapple. With your consent, you will be credited in the release notes.
- As this is a spare-time project, I cannot guarantee fixed response or fix times.

Please give me a reasonable amount of time to fix the problem before you disclose it publicly.

## Scope

Grapple is a local file manager for Windows. It runs with the privileges of the current user and does not open network
ports, run a server or send data to any service. Examples of issues in scope:

- Memory corruption or crashes triggered by crafted file names, paths, shortcuts, or folder contents
- Unintended deletion, overwriting, or disclosure of files caused by Grapple
- Unsafe handling of paths (e.g. path traversal, unexpected execution of files)
- Insecure loading of DLLs or other code next to the executable

Out of scope:

- Vulnerabilities in third-party components (Qt®, Fluent UI System Icons, Windows itself). Please report them to the
  respective projects. If an issue is caused by the way Grapple uses a component, it is in scope.
- Problems that require an attacker to already have administrator rights or write access to the Grapple installation
  folder or the user's registry hive (`HKCU\Software\TomTitan\Grapple`)
- Behavior of Windows Shell extensions (context menu handlers) installed by other software
- Feature requests and general bugs without security impact (please use
  [GitHub Issues](https://github.com/tomtitan/grapple/issues) for those)

## Third-party components

Grapple uses Qt 6 (dynamically linked) and the Fluent UI System Icons. Release builds ship with the Qt libraries
that were used to build them. If a security fix for Qt becomes available, a new Grapple release is needed to deliver
it. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
