# Video test data

One second each (`tone.opus` a tenth), made with ffmpeg 7.0.2 (libx264, its own AAC encoder); the pictures and sounds are generated, nobody's.
`C="-movflags +faststart -fflags +bitexact -flags:v +bitexact -flags:a +bitexact -map_metadata -1"` in each.

- `plain.mp4`: 160 x 96, 10 pictures a second, no B-frames, a key frame every 5. Picture N has the luma 16 + 20 N (limited
  range), its top left quarter 235. A 440 Hz tone, stereo, 48 kHz.
  `ffmpeg -f lavfi -i "color=s=160x96:r=10:d=1,format=yuv420p,geq=lum='if(lt(X,W/2)*lt(Y,H/2),235,16+N*20)':cb=128:cr=128" -f lavfi -i "sine=440:r=48000:d=1" -c:v libx264 -profile:v baseline -g 5 -crf 30 -c:a aac -b:a 24k -ac 2 $C plain.mp4`
- `turned.mp4`: the same, to be shown turned a quarter counterclockwise, as a phone's recording says it.
  `ffmpeg -display_rotation 90 -i plain.mp4 -c copy $C turned.mp4`
- `bframes.mp4`: 160 x 90, which H.264 stores in 96 rows, 30 pictures a second with 3 B-frames, a key frame every 15.
  Picture N has the luma 16 + 7 N. The tone in mono at 44.1 kHz.
  `ffmpeg -f lavfi -i "color=s=160x90:r=30:d=1,format=yuv420p,geq=lum='16+N*7':cb=128:cr=128" -f lavfi -i "sine=440:r=44100:d=1" -c:v libx264 -preset slow -bf 3 -b_strategy 0 -g 15 -crf 30 -c:a aac -b:a 24k -ac 1 $C bframes.mp4`
- `tone.ogg`: sound alone, Ogg Vorbis: the tone, stereo, 44.1 kHz.
  `ffmpeg -f lavfi -i "sine=440:r=44100:d=1" -c:a libvorbis -q:a 0 -ac 2 $C tone.ogg`
- `tone.opus`: Ogg Opus, which imlui's own decoders don't read.
  `ffmpeg -f lavfi -i "sine=440:r=48000:d=0.1" -c:a libopus -b:a 16k -ac 1 $C tone.opus`
