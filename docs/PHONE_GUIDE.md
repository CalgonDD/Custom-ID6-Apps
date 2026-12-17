# How to install the apps with your phone

No laptop needed. You plug your Android phone into the car, press a button in one app, then pick your apps in
another. Do the steps in order and don't skip any.

## What you need

- **An Android phone**, Android 10 or newer, with a USB-C port. iPhones don't work.
- **A BMW ENET cable.** One end fits the car's OBD port, the other end looks like a home internet plug.
  Bluetooth OBD dongles and USB (K+DCAN) cables don't work.
- **A USB-C to Ethernet adapter.** It joins the cable to your phone.
- **Or a Wi-Fi ENET adapter** instead of the cable and the Ethernet adapter. **This hasn't been tested on a car.**
  See [Using a Wi-Fi adapter](#using-a-wi-fi-adapter). If you can choose, use a cable.
- **A charged phone.** The adapter usually takes up the charging port.
- **Mobile data or Wi-Fi.** The Bavarian app needs the internet while you're at the car.
- **A car with iDrive ID6 (NBT Evo).** The installer checks this before it changes anything.

## Part 1: At home

Neither app is on the Google Play Store, so you download both directly. If the
 Bavarian app goes on the Play Store, we'll look at putting ours there too.

### 1. Get the Bavarian SSH app

This free app unlocks the car so ours can get in. It isn't made by us.

1. On your phone, open **[ssh.bavarian-aa.uk](https://ssh.bavarian-aa.uk/)**.
2. Scroll to **Android** and tap **Download**
   ([direct link to the APK](https://ssh.bavarian-aa.uk/downloads/bavarian-ssh-client-android.apk)).
3. Open the downloaded file and tap **Install**. If Android asks, allow your browser to install apps.

It's free. If someone charged you for it, you were scammed.

### 2. Get our app

1. On your phone, open the [Releases](../../../releases) page and download **ID6-App-Installer-Android.apk**.
2. Open the file and tap **Install**. If Play Protect says it doesn't know the app, choose **Install anyway**.
3. Open the app. If it asks to send notifications, tap **Allow**.
4. Tap **Download** at the top and wait until it finishes. **Don't skip this:** without it there's nothing to
   install.

![The Download button at the top of our app](screenshots/phone/app-1-get-apps.png)

## Part 2: In the car

### 3. Plug in

1. Park somewhere safe and put the handbrake on.
2. Switch the **ignition on**: press Start **without** touching the brake. Wait until iDrive has fully started.
3. Find the **OBD port**. It's under the dashboard on the driver's side, near your knees.
4. Plug the ENET cable into the OBD port, the other end into the adapter, and the adapter into your phone.
   With a Wi-Fi adapter, follow [Using a Wi-Fi adapter](#using-a-wi-fi-adapter) instead.
5. Leave mobile data or Wi-Fi **on**.

### 4. Unlock the car with the Bavarian app

1. Open the Bavarian app. You want **two green dots**: one at **Ethernet** and one at **Internet: connected**.
   Then tap **Next**.

   You can ignore the orange "NBTApps isn't installed" message. Our apps don't need it.

![Bavarian step 1: two green dots](screenshots/phone/bavarian-1-connect.png)

2. Tap the big **Enable** button and wait.

![Bavarian step 2: the Enable button](screenshots/phone/bavarian-2-enable.png)

3. You're done when it says **Done — SSH is enabled.**

![Bavarian says SSH is enabled](screenshots/phone/bavarian-3-done.png)

4. **Stop here.** Don't do Bavarian's steps 3 (Install) and 4 (Pair). Those are for a different app.

Don't switch the car off or restart iDrive now. That locks the car again, and you'd have to repeat this part.

The log in the Bavarian app shows your car's VIN. Cover it before you post a screenshot anywhere.

### 5. Find the car with our app

1. Open **ID6 App Installer**. Leave the cable plugged in (or stay on the adapter's Wi-Fi).
2. Tap **Find car**. The boxes fill in by themselves.
3. Look at **Head unit SSH IP**. It should say **169.254.199.119**. If it ends in **.99**, change it to
   **169.254.199.119**.

   Is **Ethernet tethering** on in your phone's hotspot settings? Then the phone gives the car an address of its own,
   such as **10.202.56.116**. Keep the one Find car fills in. If the box stays empty, type the **Head unit** address the
   Bavarian app shows. **This hasn't been tested on a car yet.**

![The Find car button](screenshots/phone/app-2-find-car.png)

### 6. Install the apps

![The install part of our app](screenshots/phone/app-3-install.png)

1. Type the **Root SSH password**. This is the one your unlock tool (the Bavarian app) gives you.
2. Type your **iDrive version** exactly as iDrive shows it, for example `NBTevo_N18092I`. It ends in a
   **letter**: the last character is usually a capital **I** (as in India), not the number 1.
3. Pick your **screen size**. Most cars are **1280 × 480**. Wide screens, such as the 7 Series (G12) and the
   M6 (F13), are **1440 × 540**. Not sure? Pick 1280 × 480. The app tells you if it's wrong.
4. Tick the apps you want. **Leave BM3 and MGFlasher alone** unless your car really runs that tune.
5. Scroll down and tap **Connect**. When a fingerprint appears, tap **Trust**.
6. Tap **Check compatibility**. If it says your car isn't supported, stop. Nothing has been changed.
7. Tap **Install selected apps** and wait. **Don't unplug the cable.** You can lock the phone: a notification
   shows it's still working.
8. When it says **Installed and verified**, tap **Restart iDrive**. The screen goes off and comes back after
   about a minute. That's normal.

### 7. Enjoy

Unplug the cable. Your apps are in iDrive under **My Vehicle**.

## Using a Wi-Fi adapter

**Nobody has tested this on a car yet.** A cable is the safer choice.

1. Download everything in part 1 first, at home.
2. In the car, do step 3, but plug the Wi-Fi adapter into the OBD port instead of the cable.
3. Turn **mobile data on**, then join the adapter's Wi-Fi network on your phone. If Android says it has no internet,
   choose to stay connected. The Bavarian app then gets its internet from mobile data.
4. Some adapters give the car other addresses than a cable does, such as **192.168.16.x**. Then **Head unit SSH IP**
   isn't 169.254.199.119. If it stays empty after **Find car**, type the address your SSH tool shows. If our app says
   that address is the **J5 co-processor**, use the head unit's other address.
   An **MHD** adapter's Wi-Fi name should say **MHD ENET**. If it says **MHD CAN** or **MHD KLINE**, it can't reach
   the head unit.
5. Do steps 4 to 6 as normal. If the Bavarian app can't find the car over Wi-Fi, use a cable.
6. Stay next to the car and stay on the adapter's Wi-Fi until the install has finished. Then unplug the adapter.

If a cable and a Wi-Fi adapter are both connected, our app uses the cable.

## It didn't work

| What you see | What to do |
| --- | --- |
| No green dot at **Ethernet** | Push both ends of the cable and the adapter in firmly. Check the ignition is on, then wait a minute. |
| No green dot at **Internet** | Turn on mobile data. |
| Bavarian can't find the car | With a cable: turn Wi-Fi off, keep mobile data on, and tap **Enable** again. |
| **No 169.254.x.x network adapter found** | Check the cable. With a Wi-Fi adapter, check your phone is on its Wi-Fi. |
| Find car finds nothing, but Bavarian unlocked the car | Type the **Head unit** address Bavarian shows and tap **Connect**. If that fails, turn **Ethernet tethering** off in your phone's hotspot settings, unplug the cable from the phone and plug it back in. Check Bavarian still finds the car, then tap **Find car** again. |
| **The car did not reply**, or **no ENET gateway replied** | Check the cable or Wi-Fi adapter and the ignition, then tap **Find car** again. Still nothing? Type the **Head unit** address the Bavarian app shows and tap **Connect**. The gateway box can stay empty. |
| **Get the apps first** | You skipped the download. Tap **File**, then **Check for app updates**, then **Download**. |
| Connection refused or timed out | The car has locked itself again, usually because iDrive restarted. Repeat step 4. |
| Wrong address, or iDrive's files are not there | Change **Head unit SSH IP** to **169.254.199.119**. |
| **Enter the full NBTevo code** | The iDrive version isn't typed right. Include `NBTevo_` and the letter at the end. |
| Wrong screen size | Pick the size the message tells you, then tap **Check compatibility** again. |
| Anything else | Open **Diagnostics** in our app, tap **Pull diagnostics**, then attach the zip from your **Downloads** folder to a [new issue](../../../issues). Say which car you have. Check the file first for anything you'd rather not share. |

## Changed your mind?

Connect the same way (steps 3 to 5), enter the password, then use **Uninstall** in our app.

You do this at your own risk. Always do it parked.
