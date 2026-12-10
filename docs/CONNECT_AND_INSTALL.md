# Connecting your laptop to the car and installing the apps

This guide covers everything from what to buy to seeing the apps under **My Vehicle**. It takes about 15 minutes
once you have the parts.

## What you need

| Item | Notes |
| --- | --- |
| **A Windows laptop** | Windows 10 or 11, 64-bit. The installer is a Windows program. |
| **A BMW ENET cable** | OBD-II plug on one end, Ethernet (RJ45) plug on the other. The same cable used for E-Sys or BimmerCode over ENET. A cheap one is fine, but it must be an **ENET** cable, not a K+DCAN (USB) cable or a Bluetooth OBD dongle. |
| **A USB Ethernet adapter** | Only if your laptop has no Ethernet port. Any USB-to-Ethernet adapter works. |
| **A tool that enables temporary SSH on your head unit** | It must support your exact iDrive firmware (for example the Bavarian SSH client). It gives you the head unit's **root SSH password**. |
| **Supported firmware** | NBT Evo ID6. The installer checks your firmware and refuses to install on one it doesn't recognise. The list is in [`source/installer-profiles.json`](../source/installer-profiles.json). |
| **A battery charger (recommended)** | The ignition stays on the whole time. A charger or maintainer keeps the battery healthy. |
| **The installer** | `ID6-App-Installer-Windows-x64.zip` from the [Releases](../../../releases) page. Unzip it to a folder. |

## 1. Get the car ready

1. Park somewhere safe, with the handbrake on.
2. Switch the **ignition on** (press Start without your foot on the brake), or start the engine if you have no
   charger. Let iDrive start fully.
3. Find the **OBD port**. It is under the dashboard on the driver's side, near your knees.

## 2. Connect the laptop

1. Plug the ENET cable into the OBD port, then into the laptop's Ethernet port (or the USB Ethernet adapter).
2. Leave Windows' network settings on **automatic** (the default). There is no IP address to type in: after
   about 30 to 60 seconds Windows gives the cable connection an address starting **169.254**. Windows may show it
   as "Unidentified network" or "No internet". That is normal.
3. If Windows asks whether the installer may use the network, choose **Allow**, including on public networks.
   The installer finds the car with a broadcast on the cable, and a firewall that blocks it stops **Find car**.

## 3. Enable temporary SSH

Run your SSH unlock tool with the same cable connected and follow its steps. Note the **root SSH password** it
gives you. SSH stays on until iDrive restarts, so install before switching the car off.

## 4. Install the apps

Open **ID6 App Installer.exe**.

1. **Connect over ENET:** choose **Find car**. The installer looks for the car on the cable and fills in:
   - **Diagnostic gateway IP**: the car's gateway.
   - **Head unit SSH IP**: this must be the main processor, usually **169.254.199.119**. If it shows
     **169.254.199.99**, that is the co-processor (J5): change it to **169.254.199.119**.
2. **Identify and install:**
   - Enter the **Root SSH password** from your unlock tool.
   - Choose your **iDrive display resolution**. Most cars are **1280 × 480**. Wider screens, such as the
     7 Series (G12) and the M6 (F13), are **1440 × 540**. If you are not sure, pick 1280 × 480: **Check
     compatibility** shows your screen's real size under Status, and refuses a size that doesn't match, so you can
     pick the right one and check again.
   - Choose **Connect**, check the **SSH host key fingerprint**, then choose **Trust**.
   - Choose **Check compatibility**. The installer reads your firmware and checks it before changing anything.
   - Tick the apps you want, then choose **Install selected apps**. Every file is read back to check it.
3. When the installer says the files are verified, choose **Restart iDrive**. iDrive is back after about a
   minute. Navigation, phone and music stop until then.
4. Open the apps from **My Vehicle**.

To update later, install the new version over the old one the same way. You do not need to uninstall first.

## If something goes wrong

| What you see | What to do |
| --- | --- |
| *No 169.254.x.x network adapter found* | The laptop has no ENET connection. Check both ends of the cable, the ignition, and that the Ethernet adapter is enabled in Windows. Wait a minute after plugging in. |
| *No ENET gateway replied* | Check the cable and ignition, and allow the installer through the Windows firewall. You can also type both IPs in yourself. |
| *Could not read libAppFramework.A.so* or *Use the main processor's address* | The installer reached the co-processor. Set **Head unit SSH IP** to **169.254.199.119**. If SSH is refused there, your unlock tool only opened SSH on the co-processor: use a tool for your exact firmware. |
| SSH connection refused or timed out | SSH is off, usually because iDrive restarted. Run the unlock tool again. |
| *The chosen resolution differs from the active iDrive resolution* | Pick the size the message names, then choose **Check compatibility** again. |
| *An install is already in progress or left an unresolved lock* | Close any other installer windows, then choose **Clear lock and install**. |
| Apps not full screen, or the picture is the wrong size | Install again with the right **iDrive display resolution**. |
| Anything else | Tick every box under **Diagnostics**, choose **Pull diagnostics**, zip the folder it saves on your Desktop and attach it to a new [GitHub issue](../../../issues) with your car model and a photo. Check the report first and remove anything you would rather not share. |

## Removing the apps

In the installer, connect as above, then use **Uninstall selected apps** or **Uninstall everything**. A backup of
anything removed is kept on the car.

## Safety

Install and test parked. You use this software at your own risk.
