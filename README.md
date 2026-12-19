<h1 align="center">Yoizentra</h1>

<p align="center">
Your Spotify lyrics, live in your Discord status.<br>
Plus a few other things I wanted in one app.
</p>

<p align="center">
  <a href="../../releases/latest"><b>Download for Windows</b></a>
</p>

<p align="center">
  <img src="docs/demo.gif" alt="Yoizentra in action" width="100%">
</p>

## Getting started

1. Download `Yoizentra.exe` from [Releases](../../releases/latest) and open it. There's nothing to install.
2. Go to **Settings > Accounts** and log in with Discord.
3. Play something on Spotify and press **Start sharing**.

That's it. Your status now follows the song, line by line. It works on Windows 10 and 11, and the app tells you when there's a new version.

## What it can do

**Lyrics.** Shows the line that's being sung in your Discord status. There's also an overlay for your desktop and a karaoke view. With Spotify Premium it stays in time with the song. On Spotify Free it can be a bit early or late.

**Discord Wrapped.** Your year on Discord: how much you wrote, who you talk to most, your servers and your time in voice. You can also save or delete your message history.

**Free games.** Keeps an eye on Steam and Epic and claims games while they're free to keep.

**Roblox Wrapped.** How many Robux you've spent, what you played, your badges, friends and limiteds.

**TikTok.** Keeps your streaks alive while the app is open, watches stories, downloads videos without the watermark, and can clear all your likes and reposts.

**Facebook.** Saves the photos from the Messenger chats you pick and puts them in one gallery. You can send photos from there to a Discord channel with a webhook.

Not sure how something works? Every part has a **How to** button in the app.

## Before you use it

> [!WARNING]
> Discord doesn't allow apps to change your status for you, so using the lyrics status can get your account banned. The chance is small, but it's there. It's your call.

## Is it safe?

You don't have to take my word for it: all the code is here, and you can build the app yourself.

- You sign in on the real Discord, Spotify or Facebook page. The app never sees your password.
- Your data stays on your PC, in `%APPDATA%\Yoizentra` and `%LOCALAPPDATA%\Yoizentra`. I don't have a server.
- The app talks only to the services you use, LRCLIB for lyrics, and GitHub for updates.

## Building it yourself

Install the Visual Studio Build Tools and pick "Desktop development with C++":

```
winget install Microsoft.VisualStudio.BuildTools
```

Then run `build.bat`, and `Yoizentra.exe` shows up next to it. To run the tests too, use `build.bat test`.

The app is written in C++20 and draws its own interface with Direct2D. The code is in `src`: `src/app` has the pages and windows, and the other folders hold the parts behind them.

<sub>The city in the intro is Warsaw. Map data © <a href="https://www.openstreetmap.org/copyright">OpenStreetMap contributors</a>, available under the ODbL.</sub>
