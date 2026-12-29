# Biblioglot on an iPad

[← Guide](README.md)

The iPad has the same app as the [phone](sync-and-phone.md#the-phone-app). It isn't in the App Store: you put it on yourself
from a Windows PC or a Mac, with a cable and your own Apple account. A free account is enough. It needs iPadOS 17 or newer, and
it runs on an iPhone too.

## Put it on the iPad

You need about 15 minutes the first time.

1. **On the PC, install iTunes and iCloud from Apple's website:**
   [iTunes](https://www.apple.com/itunes/download/win64) and
   [iCloud](https://updates.cdn-apple.com/2020/windows/001-39935-20200911-1A70AA56-F448-11EA-8CC0-99D41950005E/iCloudSetup.exe).
   The versions from the Microsoft Store don't work for this: uninstall those first. (A Mac needs neither.)
2. **Install [Sideloadly](https://sideloadly.io)**, a free program that signs an app with your Apple account and puts it on the
   iPad.
3. **Download [Biblioglot.ipa](https://github.com/cincottash/Biblioglot/releases/latest/download/Biblioglot.ipa).** That is the
   app.
4. **Connect the iPad with its cable**, unlock it and tap **Trust**. Open iTunes once and check that it shows the iPad.
5. **In Sideloadly:** choose the iPad, drag `Biblioglot.ipa` onto the window, type your Apple account's email and click
   **Start**. It asks for the password, and for the code Apple sends you. Sideloadly says it sends both only to Apple; if you'd
   rather not use your own account there, make a second one for this.
6. **On the iPad, allow it:** **Settings › General › VPN & Device Management**, tap your email, then **Trust**.
7. **Turn on Developer Mode:** **Settings › Privacy & Security › Developer Mode**. The iPad restarts and asks once more. (The
   switch only appears after step 5.)

Biblioglot is on the Home Screen. Sign in under **Settings › Sync**, and your books, places and words come over.

## Every 7 days

Apple lets an app signed with a free account run for 7 days. Then it has to be signed again; until it is, it doesn't open.
Nothing in it is lost.

- **By itself:** Sideloadly's helper (**Sideloadly Daemon**, beside the clock on the PC) signs it again before the 7 days are
  over, whenever it sees the iPad. For that without a cable: in iTunes, click the iPad ▸ **Summary** ▸ **Sync with this iPad
  over Wi-Fi**. The PC must be on, in the same Wi-Fi.
- **By hand:** connect the iPad and click **Start** in Sideloadly again.
- **Don't delete the app first.** Put the new one over the old one: your books and notes stay. (With Sync on, they're in your
  Google Drive as well.)

A free account can have 3 such apps on an iPad at a time. With a paid Apple Developer account, the app runs for a year.

**A new version** goes on the same way: download the new `Biblioglot.ipa`, drag it into Sideloadly, **Start**.

## What is different from the phone

- **Books** come from the Files app: **+** (**Add Book**), also from iCloud Drive or a USB stick.
- **Audiobooks:** copy the folder from the PC with iTunes (the iPad ▸ **File Sharing** ▸ **Biblioglot**), or put it into iCloud
  Drive. Then **+** (**Add Audiobook**) and choose it; what came through iTunes is under **On My iPad › Biblioglot**. The lock
  screen and the Control Center have the controls.
- **Voices:** the iPad's **Settings › Accessibility › Read & Speak › Voices** has better ones to download, free.

## If something doesn't work

- **Sideloadly doesn't show the iPad:** unlock the iPad, try another cable or USB port, and open iTunes once. If iTunes came
  from the Microsoft Store, uninstall it and install the one from Apple's website.
- **"Unable to Verify App" or it closes at once:** the 7 days are over, or step 6 or 7 is missing.
- **"Your maximum App ID limit has been reached":** a free account can sign 10 different apps in 7 days. Wait a few days.
