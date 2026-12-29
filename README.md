# Rec Room 3DS (Fan Demake / Port)

An unofficial fan-made port and demake of **Rec Room** for the **Nintendo 3DS** family of systems (optimized for both **Old 3DS** and **New 3DS**).

This project aims to preserve the classic Rec Room experience on handheld hardware following the shutdown of the official servers in 2026.

---

## 🎮 Key Features

* **Classic Locations:** Customizable **Dorm Room** and the social **Rec Center** hub.
* **Mini-Games & Quests:**
  * 🎯 **Paintball** — Team-based paintball battles.
  * ⚔️ **The Quest for the Golden Trophy** — Co-op adventure featuring goblins, swords, and bows,wip
  * 🏐 **Dodgeball** & **Basketball** — Classic recreational activities.
* **Maker Pen:** Functional building tool allowing players to spawn primitives and create directly on the console.
* **Multiplayer:** Support for local wireless play between 3DS consoles and custom community servers.work in progress
* **Dual-Screen UI:** Intuitive Watch Menu, inventory, friends list, and settings controlled via the bottom touchscreen.

---

## 🕹️ Controls (Optimized for Old 3DS)

* **Circle Pad:** Character movement.
* **A / B / X / Y Buttons:** Camera and look controls.
* **L / R Shoulder Buttons + Circle Pad:** Hand movement and interaction.
* **Touchscreen:** Watch Menu navigation, quick actions, Maker Pen tools, and chat.
* **Start / Select:** Pause menu and quick settings.

---

## 📦 Installation

### On Real Hardware (Requires Custom Firmware / Luma3DS):
1. Download the latest `.cia` or `.3dsx` file from the [Releases](../../releases) section.
2. Copy the file to your 3DS SD card:
   * For `.3dsx`: Place it in the `/3ds/` folder and launch via **Homebrew Launcher**.
   * For `.cia`: Install it using **FBI** and launch directly from the 3DS HOME Menu.

### On Emulator (Citra / Lime3DS):
1. Open the emulator and select `File -> Load File...`.
2. Choose the downloaded `.3dsx` or `.cci` file.

---

## 🛠️ Building from Source

To compile the project yourself, you will need **devkitPro** and **libctru** installed.

```bash
git clone https://github.com
cd rec-room-3ds
make
```

---

## ⚠️ Disclaimer

This is a non-commercial fan project created for educational and entertainment purposes. **Rec Room** is a trademark of Rec Room Inc. This project is not affiliated with, endorsed by, or connected to the original developers in any way.
Используйте код с осторожностью.
If you'd like to customize this further for your repository, let me know:
• Current build version & status (which modes are playable vs. WIP)
• Your GitHub username or project title (to update the clone link and header)
• Any specific credits or licenses (such as GPL or MIT) you want to include
Попробовать без персонализации
