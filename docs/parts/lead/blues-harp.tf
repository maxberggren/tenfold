# Blues harp: a slow blues in A, cross harp (a D harp, 2 draw on the root). The blue notes are bent
# draws that fall into their pitch, the hands open and close for the wah, a held note grows a throat
# vibrato, a twist bends 2 draw down a whole step, 4 overblow sounds F, and a flat finger opens the
# neighbouring holes for chords.
# Render: build/tenfold render docs/parts/lead/blues-harp.tf blues-harp.wav
page 0.000 4
tempo 0.010 76
key 0.100 Right
key 0.112 Right
key 0.124 Right
key 0.136 Right
key 0.148 Right
key 0.160 Right
key 0.172 Right
key 0.184 Right
key 0.196 Right
key 0.208 Right
key 0.220 Right
key 0.232 Right
key 0.244 Right
key 0.256 Right
key 0.268 Right
key 0.280 Right
key 0.292 Right
key 0.304 Right
key 0.316 Right
key 0.328 Right
key 0.340 Right
key 0.352 Right
key 0.364 Right
key 0.376 Right
key 0.388 Right
key 0.400 Right
key 0.412 Right
key 0.424 Right
key 0.436 Right
key 0.448 Right
key 0.460 Right
# The call: 2 draw, held, the hands opening; then the 3 draw bent down to C, the blue third, falling into it.
down 0.600 1 0.2460 0.15 p=0.62
up 1.863 1
glide 0.750 1.547 1 0.2460 0.85 p=0.70
down 1.942 2 0.3500 0.60 p=0.72
up 2.653 2
down 2.732 3 0.4020 0.75 p=0.60
up 3.087 3
down 3.126 4 0.3500 0.70 p=0.65
up 3.482 4
down 3.521 5 0.2460 0.80 p=0.60
up 5.258 5
# The answer, up the harp: 4 draw, 4 blow, 4 overblow (F, the flat sixth), 5 draw, 6 blow; and down.
down 5.574 6 0.4540 0.75 p=0.62
up 5.949 6
down 5.968 7 0.4020 0.75 p=0.62
up 6.343 7
down 6.363 8 0.5060 0.75 p=0.62
up 6.738 8
down 6.758 9 0.5580 0.75 p=0.62
up 7.133 9
down 7.153 10 0.6100 0.75 p=0.62
up 8.203 10
down 8.258 11 0.5580 0.75 p=0.62
up 8.633 11
down 8.653 12 0.4540 0.75 p=0.62
up 9.028 12
down 9.047 13 0.4020 0.75 p=0.62
up 9.422 13
down 9.442 14 0.3500 0.70 p=0.70
up 9.837 14
# 2 draw, a twist bending it a whole step down to G and back: the hole's two reeds and the tract.
down 9.837 15 0.2460 0.75 p=0.70 twist=0
up 11.732 15
glide 10.232 10.547 15 0.2460 0.75 p=0.75 twist=60
glide 11.021 11.258 15 0.2460 0.75 p=0.70 twist=0
# Wah: a held 4 draw, the hands closing and opening on the beat.
down 11.889 16 0.4540 0.10 p=0.70
up 14.732 16
glide 11.889 12.245 16 0.4540 0.95 p=0.72
glide 12.245 12.600 16 0.4540 0.10 p=0.72
glide 12.600 12.955 16 0.4540 0.95 p=0.72
glide 12.955 13.311 16 0.4540 0.10 p=0.72
glide 13.311 13.666 16 0.4540 0.95 p=0.72
glide 13.666 14.021 16 0.4540 0.10 p=0.72
glide 14.021 14.376 16 0.4540 0.95 p=0.72
glide 14.376 14.732 16 0.4540 0.10 p=0.72
# Chug: tongue-block chords on the draw side (a flat finger opens holes 1 to 3), then the root, held.
down 14.889 17 0.2460 0.70 p=0.75 size=3
up 15.142 17
down 15.284 18 0.2460 0.70 p=0.75 size=3
up 15.537 18
down 15.679 19 0.2460 0.70 p=0.75 size=3
up 15.932 19
down 16.074 20 0.2460 0.70 p=0.75 size=3
up 16.326 20
down 16.468 21 0.2460 0.70 p=0.75 size=3
up 16.721 21
down 16.863 22 0.2460 0.70 p=0.75 size=3
up 17.116 22
down 17.258 23 0.2460 0.85 p=0.70
up 19.626 23
# High: 8 draw, 9 draw, 9 blow, a 10 blow bend down, softly.
down 19.942 24 0.8180 0.80 p=0.45
up 20.317 24
down 20.337 25 0.9220 0.80 p=0.45
up 20.712 25
down 20.732 26 0.9740 0.80 p=0.45
up 21.482 26
down 21.521 27 0.9220 0.80 p=0.45
up 21.896 27
down 21.916 28 0.8180 0.80 p=0.45
up 22.291 28
down 22.311 29 0.7660 0.80 p=0.45
up 23.436 29
end 24.495
