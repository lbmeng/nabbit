# MHGURecomp runtime and generator source

Repository: https://github.com/morerokk/MHGURecomp

Revision: `f46132735ffa5d81fd682e2259d3d55672838336`

This directory starts with a source-only import of the pinned archive.
UPSTREAM.json records the archive digest and both original and imported
file digests. The only import normalization is a final LF for files
that lacked one. Original copyright notices and licenses are retained.

Later adaptation commits edit these files directly. CMake compiles the
tracked runtime; it does not download or patch another runtime copy.
Generated game code and user resources remain outside this directory.
