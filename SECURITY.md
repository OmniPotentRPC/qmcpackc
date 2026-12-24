# Security Policy

## Supported versions

| Version | Supported |
| ------- | --------- |
| Newest `vX.Y.Z` tag on `main` | Yes |
| Older versions | No; please upgrade to the newest tag |

## Reporting a vulnerability

Please do not open a public GitHub issue for a vulnerability that has no fix.

1. Email the maintainer, Rohit Goswami, at rgoswami@ieee.org, or
2. use GitHub's private vulnerability reporting if it is enabled for this
   repository.

Include the affected tag or commit, the platform, the QMCPACK version, and
a small reproducer.

## Security boundary

The process arm starts the program that `QmcpackParams.command` names with the
rights of the calling process and looks it up on `PATH` when the name has no
`/`. Both arms pass the system template and the section template on to QMCPACK,
whose input can name files to read and to write. A configuration from an
untrusted source is therefore as dangerous as an untrusted script.
