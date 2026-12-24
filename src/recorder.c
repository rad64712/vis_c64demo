#include "recorder.h"
#include "recording.h"
#include <stdio.h>
#include <string.h>

#define MAX_FRAMES 30000 /* about 10 minutes, 70 MB */

static FILE *file;
static int frames;

void recorder_stop(void)
{
    if (file)
        fclose(file);
    file = NULL;
}

int recorder_active(void)
{
    return file != NULL;
}

void recorder_toggle(void)
{
    RecordingHeader head = { RECORDING_MAGIC, sizeof(RecordingFrame) };
    char path[MAX_PATH + 32];
    DWORD n;

    if (file) {
        recorder_stop();
        return;
    }
    n = GetTempPathA(MAX_PATH, path);
    if (!n || n > MAX_PATH)
        return;
    strcat(path, "vis_c64demo_rec.bin");
    file = fopen(path, "wb");
    frames = 0;
    if (file && fwrite(&head, sizeof head, 1, file) != 1)
        recorder_stop();
}

void recorder_add(const winampVisModule *mod, float dt, int beat)
{
    static RecordingFrame f;

    if (!file)
        return;
    f.dt = dt;
    f.rate = mod->sRate;
    f.channels = mod->nCh;
    f.beat = beat;
    memcpy(f.spectrum, mod->spectrumData, sizeof f.spectrum);
    memcpy(f.waveform, mod->waveformData, sizeof f.waveform);
    if (fwrite(&f, sizeof f, 1, file) != 1 || ++frames >= MAX_FRAMES)
        recorder_stop();
}
