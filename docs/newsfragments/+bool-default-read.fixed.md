The vendored c-capnproto generator reads a `Bool` with a default of true correctly at every bit position, so a reader built from it sees `PotentialResult.forcesValid = false`.
