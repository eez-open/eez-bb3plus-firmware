# The version of BB3+, for all builds and the packages (packaging/version.mjs). A release
# has the tag v<version>.<n>, e.g. v0.1.3.
set(BB3_VERSION 0.1)

string(REPLACE "." ";" BB3_VERSION_PARTS "${BB3_VERSION}")
list(GET BB3_VERSION_PARTS 0 BB3_VERSION_MAJOR)
list(GET BB3_VERSION_PARTS 1 BB3_VERSION_MINOR)
