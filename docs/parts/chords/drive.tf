# Chords demo: DRIVE, the high-gain rhythm guitar, at 140 BPM in A minor.
# One ← from PAD wraps round to DRIVE (the last sound). The bottom row is
# the 5: bare power chords, root, fifth and octave, which stay clear
# through all that gain. A tap on the rail picks the gate (its x) and its
# length (its y): low on the rail is short, and a short gate palm-mutes
# the strings into chugs; tap the same gate again to go back to HOLD and
# let the chords ring. The upper rows are E-shape barre chords, played
# with the guitar's volume knob rolled back so their thirds stay clear.
# Two takes of every stroke, one hard left and one hard right.
tempo 0 140
page 0.01 3
key 0.02 Left
# 8THS, a short gate: palm-muted chugs on A5, then a stab on the bVI and bVII.
tap 0.05 0.3125 0.83 len=0.05
down 0.200 1 0.0714 0.08 p=0.70
up 3.600 1
down 3.630 2 0.7857 0.08 p=0.85
up 4.420 2
down 4.430 3 0.9286 0.08 p=0.85
up 5.270 3
# 16THS, the same short gate: a gallop of chugs on E5 and F5.
tap 5.290 0.8125 0.83 len=0.05
down 5.300 4 0.6429 0.08 p=0.75
up 7.000 4
down 7.020 5 0.7857 0.08 p=0.75
up 8.700 5
# Back to HOLD (tap the 16THS again): power chords left to ring and sustain.
tap 8.600 0.8125 0.83 len=0.05
down 8.720 6 0.0714 0.08 p=0.80
up 10.400 6
down 10.420 7 0.7857 0.08 p=0.80
up 12.100 7
down 12.120 8 0.9286 0.08 p=0.85
up 13.800 8
# The full chords, rung open: Am and F on the triad row, G7 on the seventh.
down 13.900 9 0.0714 0.40 p=0.70
up 15.500 9
down 15.520 10 0.7857 0.40 p=0.70
up 17.100 10
down 17.120 11 0.9286 0.72 p=0.70
up 18.900 11
end 20.0
