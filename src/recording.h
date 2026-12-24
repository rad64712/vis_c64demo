/* File format of the F8 recordings: one header, then one block per frame. */
#ifndef RECORDING_H
#define RECORDING_H

#define RECORDING_MAGIC "C64VIS1" /* 8 bytes with the final zero */

typedef struct {
    char magic[8];
    int frame_size; /* sizeof(RecordingFrame), catches old files */
} RecordingHeader;

typedef struct {
    float dt; /* seconds since the frame before */
    int rate, channels, beat;
    unsigned char spectrum[2][576];
    unsigned char waveform[2][576];
} RecordingFrame;

#endif
