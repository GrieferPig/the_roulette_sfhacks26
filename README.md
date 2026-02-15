# The Roulette — Smart E-Waste Reuse Bin

> A disk-like e-waste recycling device with 5 secure slots, auto slot selection powered by servo motor, camera capture, Raspberry Pi as controller, and a touchscreen with UI.

## What Is It

**The Roulette** is a physical bin designed specifically for **small e-waste that's still useful** — cables, chargers, adapters, dongles, sensors, dev boards, and misc. maker bits.

Most e-waste bins treat everything as trash, but a lot of what gets dumped is still functional and easily reusable by someone else. The Roulette turns "toss and forget" into a frictionless reuse loop through a **rotating drum with slots + online inventory browsing + claim-and-retrieve** workflow.

### Core Mechanic

- When an item is **dropped off**, it gets assigned to a specific slot, photographed, AI-analyzed, and listed in an online inventory.
- When an item is **claimed**, the drum rotates to that slot for retrieval.
- No rummaging. No mystery pile. Just pick the slot and grab the item.

## System Architecture

```
┌──────────────┐    USB Serial    ┌─────────────────────┐    Serial    ┌────────────────┐
│  ESP32-CAM   │ ───────────────► │   Raspberry Pi 5    │ ───────────► │  RP2040 (Pico) │
│  Image Cap.  │                  │  Controller + Touch  │              │  Servo Control  │
└──────────────┘                  └────────┬────────────┘              └────────────────┘
                                           │
                                           │ HTTP
                                           ▼
                                  ┌─────────────────────┐
                                  │  Gemini API Daemon   │
                                  │  Image Analysis      │
                                  └─────────────────────┘
                                           │
                                           │
                                           ▼
                              ┌──────────────────────────┐
                              │    Node.js Backend        │
                              │    Inventory & API        │
                              ├──────────────────────────┤
                              │    Vue.js Frontend        │
                              │    Browse & Claim         │
                              └──────────────────────────┘
```

## Hardware

| Component | Role |
|-----------|------|
| **ESP32-CAM** | Camera module; captures item images and streams them to the Raspberry Pi over high-speed USB serial |
| **Raspberry Pi 5** | Main controller; runs the touchscreen UI, vision pipeline, and system orchestration |
| **Raspberry Pi Pico (RP2040)** | Handles servo PWM control for precise drum rotation |
| **Servo Motor** | Drives the 5-slot rotating drum for automatic slot selection |
| **Touchscreen** | User-facing interface built with the LVGL graphics library |
| **Rotating Drum (5 Slots)** | Item storage structure; each slot is isolated to prevent tangling and damage |

## Software

### Touchscreen UI (`lvgl/`)

An embedded touchscreen interface built with the **LVGL** graphics library in C, running on the Raspberry Pi. It implements a full state machine covering two user flows:

- **Dispose flow**: auto-assign slot → place item → camera capture → AI analysis → confirm entry
- **Claim flow**: select slot → drum rotates → retrieve item

### Vision Recognition (`gemini_api_daemon.py`)

A **FastAPI** service powered by the **Google Gemini API** that analyzes captured images to:

- Determine if the item is a valid electronic part
- Identify the part name and type
- Assess the item's condition
- Generate a brief description

### Camera Firmware (`esp-cam/`)

Embedded firmware for the ESP32-CAM (C / ESP-IDF). Handles camera initialization, image capture, and UART serial transmission of image data to the Raspberry Pi.

### Servo Control (`rp2040-servo/`)

Arduino firmware running on the Raspberry Pi Pico. Receives angle commands over serial and drives the servo to rotate the drum to the target slot.

### Backend (`server/`)

A Node.js HTTP server providing RESTful APIs for inventory management — bin registration, item creation, item claiming, and more.

### Frontend (`server/frontend/`)

A **Vue 3 + Vite** web application that lets users remotely browse all items across bins, view photos and descriptions, and submit claim requests.

### 3D Models (`models/`)

Mechanical enclosure and structure designed in **SolidWorks**, including the rotating drum, bearing mounts, connectors, and the full assembly.

## Tech Stack

- **Embedded UI**: C / LVGL
- **Vision**: Python / FastAPI / Google Gemini API
- **Camera Firmware**: C / ESP-IDF (ESP32-CAM)
- **Servo Control**: C++ / Arduino (RP2040)
- **Backend**: Node.js
- **Frontend**: Vue 3 / Vite
- **Mechanical Design**: SolidWorks
- **Hardware**: Raspberry Pi 5 / Raspberry Pi Pico / ESP32-CAM

## Use Cases

- Makerspaces and hackathon venues
- University labs and engineering departments
- Office electronics sharing stations
- Community e-component recycling hubs

## Example Items

- USB-C / HDMI cables
- Laptop chargers and barrel adapters
- Sensors, dev boards, breakout boards
- Dongles, hubs, SD cards
- Small tools and electronic odds-and-ends

## Background

Built for **SF Hacks 2026**.
