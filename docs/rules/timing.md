# Game timing — verified

## Clock

A 60 Hz timer interrupt increments the game clock (the clock object is
created with a frequency of 60; the timer callback only increments the
counter).

## Steps per frame

Every frame of the main loop:

```
if paused:            last = clock
elif first frame:     steps = 1
else:                 steps = min(8, (clock - last) * 8 / 60)
if steps > 0:         last = clock; advance the game by `steps`
```

So the simulation runs at about 8 steps per second (one per 7.5 clock ticks;
the remainder of the division is dropped whenever a step is taken, so the
effective rate is one step every 8 ticks when frames come every tick).

Advancing by `steps` moves two animation counters (a 0..3 counter and the
0..7 tree sway frame) by `steps` and runs every player's update once with the
step count as a parameter.

## Speed

Each step runs the game's update `speed` times (default 1). With a speed
above 5 the main loop advances by exactly 1 step per frame (so the speed
is then `speed` updates a frame).

- **V** (acceleration) switches the speed between 1 and 2, not while paused.
  While it is above 1, a runner with a stopwatch (IO.DAT `iocon_146`) shows
  at the right edge of the map.
- **The cheat**: the last six letters typed being *winter* switch cheat mode
  on or off (sound effect 58; a red "!", `iocon_057`, shows while it is on).
  Then Alt+1 … Alt+6 set the speed to 1, 2, 5, 10, 25 or 100.

## In the port

`StepClock` (in `src/sim/game.h`) reproduces the step calculation exactly. The
port then runs `steps` single ticks instead of one update with a step count,
which keeps the simulation independent of frame timing (deterministic for
replays and multiplayer).

## Also observed in the main loop

- Player start positions are shuffled with 100 random swaps unless the game
  setup disables it.
- The `_Y` (low-memory) sprite archives are used with a "lowmem" option or when
  less than 6 MB of memory is available.
