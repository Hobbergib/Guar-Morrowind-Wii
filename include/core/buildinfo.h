/*
 * buildinfo.h - which build this is, so a test report can be matched to its
 * code. The version comes from git (see the Makefile).
 */
#ifndef GUAR_CORE_BUILDINFO_H
#define GUAR_CORE_BUILDINFO_H

/* The git version, like "798e942", with "-dirty" if there were uncommitted
 * changes; "unknown" outside a git checkout. */
const char *buildinfo_version(void);

#endif
