/*
    Name:        replays.c
    Description: lists, describes, and deletes saved input replays (replays.h)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
*/
#include "replays.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dirent.h>
#endif

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int cmp_desc(const void *a, const void *b)
{
	return strcmp((const char *)b, (const char *)a);
}

int replays_list(const char *folder, char names[][REPLAY_NAME], int max)
{
	int count = 0;
#ifdef _WIN32
	char pat[1024];
	snprintf(pat, sizeof(pat), "%s\\*.inp", folder);
	WIN32_FIND_DATAA fd;
	HANDLE h = FindFirstFileA(pat, &fd);
	if (h == INVALID_HANDLE_VALUE)
		return 0;
	do
	{
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			continue;
		const size_t len = strlen(fd.cFileName);
		if (len > 4 && len - 4 < REPLAY_NAME && count < max)
		{
			memcpy(names[count], fd.cFileName, len - 4);
			names[count][len - 4] = '\0';
			count++;
		}
	} while (FindNextFileA(h, &fd));
	FindClose(h);
#else
	DIR *d = opendir(folder);
	if (!d) return 0;
	struct dirent *e;
	while ((e = readdir(d)) != NULL)
	{
		const size_t len = strlen(e->d_name);
		if (len > 4 && strcmp(e->d_name + len - 4, ".inp") == 0 && len - 4 < REPLAY_NAME && count < max)
		{
			memcpy(names[count], e->d_name, len - 4);
			names[count][len - 4] = '\0';
			count++;
		}
	}
	closedir(d);
#endif
	if (count > 1)
		qsort(names, (size_t)count, REPLAY_NAME, cmp_desc);
	return count;
}

void replays_delete(const char *folder, const char *name)
{
	char path[1024];
	snprintf(path, sizeof(path), "%s/%s.inp", folder, name);
	remove(path);
}

void replays_describe(const char *name, char *label, int label_size, char *value, int value_size)
{
	/* Format: YYYYMMDD-HHMMSS-mode-SSSS -> "MM-DD HH:MM" / "MAME MM:SS" */
	int y, mo, d, h, mi, s, secs = 0;
	char mode[16] = "mame";
	if (sscanf(name, "%4d%2d%2d-%2d%2d%2d-%15[^-]-%d", &y, &mo, &d, &h, &mi, &s, mode, &secs) >= 7)
	{
		snprintf(label, (size_t)label_size, "%02d-%02d %02d:%02d", mo, d, h, mi);
		for (char *p = mode; *p; p++) *p = (char)toupper((unsigned char)*p);
		snprintf(value, (size_t)value_size, "%s %02d:%02d", mode, secs / 60, secs % 60);
	}
	else
	{
		snprintf(label, (size_t)label_size, "%.*s", label_size - 1, name);
		snprintf(value, (size_t)value_size, "REPLAY");
	}
}
