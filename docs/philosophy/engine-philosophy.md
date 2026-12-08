# Engine Philosophy

PixelRoot32 is a one-person project. I am not an electronics engineer, and there is no team behind it: it grew out of curiosity and a long affection for 90s
retro games, with plenty of experimentation along the way.

The journey started with a simple Raspberry Pi Zero project (PiGRRL Zero), exploring how far limited hardware could go. From there, the challenge evolved: rendering small games, experimenting with engines like Godot under constraints, and eventually discovering the ESP32 as a surprisingly capable platform for game development.

I come from mobile development and had very little C++ when I started, so this has been a leap into a different domain. What made it possible is how much
knowledge is reachable today, AI-assisted tools included. It is still a project about exploring a field out of curiosity rather than formal specialization.

PixelRoot32 is a personal exploration of what a small board can do when the constraints shape the design.

---

## Core Principles

* **Constraints drive design**Limited hardware is not a limitation, but a creative constraint that shapes better, simpler systems.
* **Determinism over convenience**The engine favors predictable behavior over abstractions that hide complexity.
* **No hidden costs**No runtime allocations, no implicit work — everything is explicit and under control.
* **Simplicity over complexity**Systems are designed to be understandable, hackable, and transparent.
* **Learning by building**PixelRoot32 is as much a learning journey as it is a game engine.
* **Retro-inspired, not retro-limited**Inspired by 90s games, but built with modern tools and ideas.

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
