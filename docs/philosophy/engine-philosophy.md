# Engine Philosophy

PixelRoot32 is a one-person project. I come from mobile development, not
electronics, and there is no team behind it. It started from curiosity and a
long affection for 90s games, and that is still what drives it.

The first build ran on a Raspberry Pi Zero (PiGRRL Zero), with a small screen
and very little memory. After that came small game experiments, Godot under the
same constraints, and finally the ESP32, which turned out to be a much better
game platform than its specs suggest.

I had almost no C++ when I began. Two things made the jump possible: how much
material is reachable today, and AI assistants that answer questions at the
speed I need them answered.

So yes, I use AI as a coding assistant across the engine. The design and the
architecture are mine, and so are the calls about what ships. The assistant
speeds up implementation and documentation, and writes a good share of the
tests. I would rather say that plainly than let people guess.

PixelRoot32 is a personal exploration of what a small board can do when the
memory budget is the design brief.

---

## Core Principles

* **Constraints drive design**: limited hardware is not a limitation, but a creative constraint that shapes better, simpler systems.
* **Determinism over convenience**: the engine favors predictable behavior over abstractions that hide complexity.
* **No hidden costs**: no runtime allocations and no implicit work. Everything is explicit and under control.
* **Simplicity over complexity**: systems are designed to be understandable, hackable and transparent.
* **Learning by building**: PixelRoot32 is as much a learning journey as it is a game engine.
* **Retro-inspired, not retro-limited**: inspired by 90s games, but built with modern tools and ideas.

---

## Philosophy in Practice

This philosophy translates into concrete decisions:

* No exceptions or RTTI
* Fixed memory strategies and object pooling
* Explicit ownership (`std::unique_ptr`)
* Integer-friendly rendering pipelines
* Compile-time modular systems
* Minimal dependencies
  
---

## Acknowledgements

PixelRoot32 was heavily inspired by the work of nbourre and the ESP32 Game Engine project:[GitHub - nbourre/ESP32-Game-Engine · GitHub](https://github.com/nbourre/ESP32-Game-Engine)

This project builds upon that inspiration with a focus on structure, determinism, and long-term maintainability.
