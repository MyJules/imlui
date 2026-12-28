# Video test data

One second each (`tone.opus` a tenth, `tracks.mp4` three, `no-pictures-long.mp4` four), made with ffmpeg 7.0.2 (libx264, its own AAC encoder); the pictures and sounds are generated, nobody's.
`C="-movflags +faststart -fflags +bitexact -flags:v +bitexact -flags:a +bitexact -map_metadata -1"` in each.

- `plain.mp4`: 160 x 96, 10 pictures a second, no B-frames, a key frame every 5. Picture N has the luma 16 + 20 N (limited
  range), its top left quarter 235. A 440 Hz tone, stereo, 48 kHz.
  `ffmpeg -f lavfi -i "color=s=160x96:r=10:d=1,format=yuv420p,geq=lum='if(lt(X,W/2)*lt(Y,H/2),235,16+N*20)':cb=128:cr=128" -f lavfi -i "sine=440:r=48000:d=1" -c:v libx264 -profile:v baseline -g 5 -crf 30 -c:a aac -b:a 24k -ac 2 $C plain.mp4`
- `live.mp4`: `plain.mp4` in fragments, which doesn't say how long it is.
  `ffmpeg -i plain.mp4 -c copy -movflags +empty_moov+frag_keyframe -fflags +bitexact -flags:v +bitexact -flags:a +bitexact -map_metadata -1 live.mp4`
- `tracks.mp4`: three seconds, `plain.mp4`'s pictures but for the luma, 16 + 7 N, and a key frame every 15; two sounds:
  the first English, "Commentary", mono, 48 kHz, quiet, the second German, stereo, 44.1 kHz, loud, the default.
  `ffmpeg -f lavfi -i "color=s=160x96:r=10:d=3,format=yuv420p,geq=lum='if(lt(X,W/2)*lt(Y,H/2),235,16+N*7)':cb=128:cr=128" -f lavfi -i "sine=440:r=48000:d=3" -f lavfi -i "sine=880:r=44100:d=3,volume=4" -map 0 -map 1 -map 2 -c:v libx264 -profile:v baseline -g 15 -sc_threshold 0 -crf 30 -c:a aac -b:a 16k -ac:a:0 1 -ac:a:1 2 $C -metadata:s:a:0 language=eng -metadata:s:a:0 title=Commentary -metadata:s:a:0 handler_name=Commentary -metadata:s:a:1 language=deu -disposition:a:0 0 -disposition:a:1 default tracks.mp4`
- `turned.mp4`: `plain.mp4`, to be shown turned a quarter counterclockwise, as a phone's recording says it.
  `ffmpeg -display_rotation 90 -i plain.mp4 -c copy $C turned.mp4`
- `bframes.mp4`: 160 x 90, which H.264 stores in 96 rows, 30 pictures a second with 3 B-frames, a key frame every 15.
  Picture N has the luma 16 + 7 N. The tone in mono at 44.1 kHz.
  `ffmpeg -f lavfi -i "color=s=160x90:r=30:d=1,format=yuv420p,geq=lum='16+N*7':cb=128:cr=128" -f lavfi -i "sine=440:r=44100:d=1" -c:v libx264 -preset slow -bf 3 -b_strategy 0 -g 15 -crf 30 -c:a aac -b:a 24k -ac 1 $C bframes.mp4`
- `tone.ogg`: sound alone, Ogg Vorbis: the tone, stereo, 44.1 kHz.
  `ffmpeg -f lavfi -i "sine=440:r=44100:d=1" -c:a libvorbis -q:a 0 -ac 2 $C tone.ogg`
- `tone.opus`: Ogg Opus, which imlui's own decoders don't read.
  `ffmpeg -f lavfi -i "sine=440:r=48000:d=0.1" -c:a libopus -b:a 16k -ac 1 $C tone.opus`
- `cut.mp4`: `bframes.mp4` from 0.2 s on, not encoded again: it starts at the key frame before, and its edit lists say
  how much is only decoded.
  `ffmpeg -ss 0.2 -i bframes.mp4 -c copy $C cut.mp4`
- `no-pictures.mp4`: `plain.mp4` with the type of each NAL unit of its pictures (the low five bits of the byte after its
  length) set to 12, filler data, which a decoder skips: it opens, its sound plays, and no picture ever comes.
  `no-pictures-long.mp4` is the same of 100 pictures, 64 x 48, 25 a second.
- `vp9.mp4`: `plain.mp4`'s pictures in VP9, 8 bits.
  `ffmpeg -i plain.mp4 -an -c:v libvpx-vp9 -crf 30 -b:v 0 -g 5 $C vp9.mp4`
- `odd.mp4`: a test picture of 161 x 91 in VP9, whose last U and V are for one pixel each way, not two.
  `ffmpeg -f lavfi -i "testsrc2=s=161x91:r=10:d=0.5,format=yuv444p,format=yuv420p" -c:v libvpx-vp9 -crf 45 -b:v 0 $C odd.mp4`
- `packed.mov`: two pictures, 48 x 32, not compressed, Y, U and V in one plane (YUY2). For Linux.
  `ffmpeg -f lavfi -i "testsrc2=s=48x32:r=10:d=0.2" -c:v rawvideo -pix_fmt yuyv422 $C packed.mov`
- `wide.mp4`: gray, stored 120 x 90 with pixels of 4:3, to be shown 160 x 90.
  `ffmpeg -f lavfi -i "color=s=120x90:r=10:d=0.5:c=gray,setsar=4/3" -c:v libx264 -crf 20 $C wide.mp4`
- `moving.mp4`: a test picture that moves, 320 x 180 (large enough for every GPU's decoder; stored in 192 rows), 2 s of 30
  pictures a second with B-frames, a key frame every 15, and the tone, stereo.
  `ffmpeg -f lavfi -i "testsrc2=s=320x180:r=30:d=2" -f lavfi -i "sine=440:r=48000:d=2" -c:v libx264 -pix_fmt yuv420p -bf 2 -g 15 -crf 35 -c:a aac -b:a 24k -ac 2 $C moving.mp4`
- `moving-vp9.mp4`, `moving-av1.mp4`, `moving-hdr.mp4` (AV1, 10 bits, said to be HDR10), `moving-hevc.mp4`: 0.3 s of the
  same picture, `ffmpeg -f lavfi -i "testsrc2=s=320x180:r=30:d=0.3" ... $C` with
  `-c:v libvpx-vp9 -pix_fmt yuv420p -crf 45 -b:v 0`,
  `-c:v libaom-av1 -pix_fmt yuv420p -crf 45 -cpu-used 4`,
  `-c:v libaom-av1 -pix_fmt yuv420p10le -crf 45 -cpu-used 4 -colorspace bt2020nc -color_primaries bt2020 -color_trc smpte2084 -color_range tv` and
  `-c:v libx265 -pix_fmt yuv420p -crf 38 -tag:v hvc1 -x265-params "info=0:log-level=none"`.

- `odd-vp9.mp4`: 161 x 91 of it, in VP9 as `moving-vp9.mp4`: `testsrc2=s=320x180:r=30:d=0.3,format=yuv444p,crop=161:91:exact=1`.
- `cropped.mp4`: the same, 192 x 128 in H.264 (`-crf 35 -x264-params info=0`), of which 166 x 114 are to be seen, from
  (6, 10) on: `-bsf:v h264_metadata=crop_left=6:crop_top=10:crop_right=20:crop_bottom=4`.

`hls/`, a second each, for Linux: `qualities.m3u8` (two qualities, each with its own sound), `sounds.m3u8` (two qualities,
each with two languages in lists of their own) and `live.m3u8` (a list without an end). Made with ffmpeg 8.0.1; picture N
has the luma 16 + 7 N, the sounds are tones. The lists are written by hand.
`P="color=s=160x96:r=10:d=1,format=yuv420p,geq=lum='16+N*7':cb=128:cr=128"`,
`V="-c:v libx264 -profile:v baseline -g 10 -crf 35 -x264-params info=0"`,
`B="-fflags +bitexact -flags:v +bitexact -flags:a +bitexact -map_metadata -1 -muxdelay 0 -f mpegts"`:

- `high.ts`, and `low.ts` with `scale=80x48`: `ffmpeg -f lavfi -i "$P" -f lavfi -i "sine=440:r=48000:d=1" -vf scale=160x96 $V -c:a aac -b:a 16k -ac 1 $B high.ts`
- `high-silent.ts`, `low-silent.ts`: the same without the sound.
- `live.ts`: three seconds of black, as FFmpeg waits for more at the end of a shorter list to know what is in it:
  `ffmpeg -f lavfi -i "color=s=160x96:r=10:d=3,format=yuv420p" -f lavfi -i "sine=440:r=48000:d=3" $V -c:a aac -b:a 16k -ac 1 $B live.ts`
- `one.ts`, and `two.ts` with 880 Hz: `ffmpeg -f lavfi -i "sine=440:r=48000:d=1" -c:a aac -b:a 16k -ac 1 $B one.ts`

Half a second of five equal pictures, 160 x 96, a color in each quarter (top left, top right, bottom left, bottom right),
given by its 10-bit Y, U and V in limited range:
`Q="color=s=160x96:r=10:d=0.5,format=yuv420p10le,geq=lum='if(lt(Y,H/2),if(lt(X,W/2),$1,$2),if(lt(X,W/2),$3,$4))':cb='if(lt(Y,H/2),512,if(lt(X,W/2),$5,512))':cr='if(lt(Y,H/2),512,if(lt(X,W/2),$6,512))'"`

- `deep.mp4`, `deep422.mp4`, `full444.mp4`: white, half gray, BT.709's red and black (940 502 250 64, red's U and V 409
  960), in H.264 with 10 bits 4:2:0, 10 bits 4:2:2 and 8 bits 4:4:4.
  `ffmpeg -f lavfi -i "$Q" [-pix_fmt yuv422p10le | -pix_fmt yuv444p] -c:v libx264 -crf 20 -colorspace bt709 -color_primaries bt709 -color_trc bt709 $C deep.mp4`
- `hdr10.mp4` (HEVC), `hdr10-av1.mp4`: paper white (203 nits), a gray card (26), a dark red (50, 10, 10 in BT.709's
  colors) and 1000 nits, in PQ and BT.2020 (573 397 363 723, red's 494 552); the HEVC one with HDR10's metadata.
  `ffmpeg -f lavfi -i "$Q" -c:v libx265 -tag:v hvc1 -crf 20 -x265-params "info=0:hdr10=1:max-cll=1000,400:master-display=G(13250,34500)B(7500,3000)R(34000,16000)WP(15635,16450)L(10000000,50)" -colorspace bt2020nc -color_primaries bt2020 -color_trc smpte2084 -color_range tv $C hdr10.mp4`,
  the other with `-c:v libaom-av1 -crf 20 -cpu-used 4`.
- `hlg.mp4` (HEVC), `hlg-av1.mp4`: the same light in HLG (721 396 343 940, red's 479 593), with
  `-color_trc arib-std-b67` and no metadata.
