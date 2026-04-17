// SPDX-License-Identifier: GPL-3.0-only
// SPDX-FileCopyrightText: Copyright The C47 Authors

// Android HAL: I/O
//
// All save/load files live in the app's per-user files dir. The JNI bridge
// sets this path at init time via c47_android_set_state_dir() and the
// filesystem layout below is rooted there. No file chooser on Android —
// file selection is a no-op that always returns the canonical path.

#include "c47.h"

#include <errno.h>
#include <string.h>
#include <sys/stat.h>

#pragma GCC diagnostic ignored "-Wunused-parameter"

#define FILENAME_BUFFER_LENGTH 512

static FILE *_ioFileHandle = NULL;
static char  _stateDir[FILENAME_BUFFER_LENGTH] = ".";

void c47_android_set_state_dir(const char *dir) {
  if(dir == NULL) return;
  strncpy(_stateDir, dir, sizeof(_stateDir) - 1);
  _stateDir[sizeof(_stateDir) - 1] = '\0';
}

static int create_dir(const char *dir) {
  int ret = mkdir(dir, 0775);
  if(ret != 0 && errno != EEXIST) {
    return -1;
  }
  return 0;
}

static const char *path_for(ioFilePath_t path) {
  switch(path) {
    case ioPathManualSave:   return SAVE_FILE;
    case ioPathAutoSave:     return AUTO_SAVE_FILE;
    case ioPathBackup:       return "backup.sav";
    default:                 return "misc.dat";
  }
}

static void build_path(char *out, size_t outLen, ioFilePath_t path) {
  snprintf(out, outLen, "%s/%s", _stateDir, path_for(path));
}

int ioFileOpen(ioFilePath_t path, ioFileMode_t mode) {
  char filename[FILENAME_BUFFER_LENGTH];
  build_path(filename, sizeof(filename), path);

  create_dir(_stateDir);

  const char *fmode =
      mode == ioModeRead   ? "rb"
    : mode == ioModeWrite  ? "wb"
    : mode == ioModeUpdate ? "rb+"
                           : "rb";

  _ioFileHandle = fopen(filename, fmode);
  if(_ioFileHandle == NULL) {
    return FILE_ERROR;
  }
  return FILE_OK;
}

void ioFileWrite(const void *buffer, uint32_t size) {
  if(_ioFileHandle) fwrite(buffer, 1, size, _ioFileHandle);
}

uint32_t ioFileRead(void *buffer, uint32_t size) {
  if(!_ioFileHandle) return 0;
  return (uint32_t)fread(buffer, 1, size, _ioFileHandle);
}

void ioFileSeek(uint32_t position) {
  if(_ioFileHandle) fseek(_ioFileHandle, position, SEEK_SET);
}

void ioFileClose(void) {
  if(_ioFileHandle) {
    fclose(_ioFileHandle);
    _ioFileHandle = NULL;
  }
}

int ioEof(void) {
  return _ioFileHandle ? feof(_ioFileHandle) : 1;
}

int ioFileRemove(ioFilePath_t path, uint32_t *errorNumber) {
  char filename[FILENAME_BUFFER_LENGTH];
  build_path(filename, sizeof(filename), path);
  if(remove(filename) == 0) {
    return FILE_OK;
  }
  if(errorNumber) *errorNumber = (uint32_t)errno;
  return FILE_ERROR;
}

// File-chooser callbacks: no UI on Android yet — callers fall back to the
// canonical path returned by path_for().
int save_statefile   (const char *fpath, const char *fname, void *data) { return MRET_SAVESTATE; }
int load_statefile   (const char *fpath, const char *fname, void *data) { return MRET_LOADSTATE; }
int save_programfile (const char *fpath, const char *fname, void *data) { return MRET_SAVESTATE; }
int load_programfile (const char *fpath, const char *fname, void *data) { return MRET_LOADSTATE; }

void show_warning(char *string) {
  // TODO: surface to Kotlin via JNI callback once a channel exists.
}

void fnDiskInfo(uint16_t unusedButMandatoryParameter) {}
