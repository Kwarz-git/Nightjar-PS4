# Patches to FFmpeg

- `ffmpeg-videodec2.patch`: the `h264_videodec2` decoder, which uses the PS4's video decoder through
  `libSceVideodec2`. Copied unchanged from [switchfin](https://github.com/dragonflylee/switchfin)
  (`scripts/ps4/ffmpeg/videodec2.patch`, commit 30ad2bfc). LGPL 2.1 or later, as its file headers say.
  Its decode flow follows the Moonlight-ps4 project.
- `ffmpeg-videodec2-ps4.patch`: our changes. The picture is read from video memory with streaming
  loads and handed out as YUV420P, which FFmpeg's scaler converts fastest; the decoder's settings
  follow the Moonlight-ps4 client; pictures are written to cached (ONION)
  memory, which the processor reads some fifty times faster than the usual GARLIC; each call into Sony's library is announced in the log first.
