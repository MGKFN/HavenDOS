/* ================================================================
   shell/guide.c  --  the user guide.  Rewritten for v0.9.5.

   The guide this replaces was written for 0.6. It told people their
   files lived in RAMFS "and are lost on reboot (by design)", listed
   the built-in accounts with their passwords, sent them to `sysinfo`
   and `dashboard`, called `h` an alias for help, and knew nothing of
   installing, updating, USB sticks, the network, Settings or anything
   else from the two years since. Kyan's photo of page 1 is why this
   file exists.

   v0.9.21.3: written again for the HavenDOS of today. The 0.9.5 text said
   Wi-Fi did not work yet and that a USB stick could only be read, and had
   nothing about the App Library, Bluetooth, snapping or Reset.

   Read in a window (shell/pxdoc.c), or through the scrolling viewer of
   `man` where there are no pixels. `guide <n>` opens on page n.

   Everything here was checked against the code it describes. Command
   names are written in the text, so when one is renamed this file
   must change too; tools/check_help.py fails the build if an example
   line ("> command ...") starts with a command the shell does not have.
   ================================================================ */
#include "types.h"

extern void man_pages_view(const char *const *titles, const char *const *texts, int n, int start);
extern int  atoi(const char*);

static const char *const titles[] = {
    "Guide 1 -- Welcome",
    "Guide 2 -- The desktop",
    "Guide 3 -- Keys worth knowing",
    "Guide 4 -- Apps, and getting more",
    "Guide 5 -- Files, disks and USB sticks",
    "Guide 6 -- Wi-Fi, Bluetooth, internet",
    "Guide 7 -- The Terminal",
    "Guide 8 -- Scripts and programs",
    "Guide 9 -- Settings and accounts",
    "Guide 10 -- Installing and updating",
    "Guide 11 -- When something goes wrong",
};

static const char *const pages[] = {
/* 1 */
"# Welcome to HavenDOS\n"
"HavenDOS is an operating system written from scratch in C and assembly by "
"Tech Haven Studios. GRUB starts it; the kernel, the drivers, the files, the "
"network, the desktop and the apps after that are its own. It runs on 32-bit "
"and 64-bit PCs.\n"
"\n"
"# Three things to try first\n"
"- Press the Windows key and type a few letters of what you want: an app, a "
"setting or a file.\n"
"- Open App Library for games, Haven Office, Discord and more.\n"
"- Open Settings > Personalization to make it yours.\n"
"\n"
"# Looking something up\n"
"> help\tin the Terminal: the topics, and the commands in each\n"
"> help <command>\thow to use one command\n"
"> man <command>\tits full page; the Manual app has them all\n"
"> guide <n>\topens this guide on page n\n"
"\n"
"# Live or installed\n"
"Started from the ISO or a USB stick, HavenDOS is a live session: it runs "
"from memory, leaves the PC's own disks alone and keeps nothing when you "
"switch off. Installed on a disk (page 10), it keeps your files, settings "
"and accounts.\n",

/* 2 */
"# Start and the taskbar\n"
"- The Windows key, or a click on the TH button, opens Start. Typing searches "
"apps, settings and files.\n"
"- In Start, right-click an app to pin it to the desktop, the taskbar or your "
"favourites.\n"
"- The icons beside the clock are for Bluetooth, Wi-Fi, sound and the "
"battery. A click on one opens its panel, a click on the clock the calendar.\n"
"\n"
"# Windows\n"
"- Drag a window by its title bar, and make it larger or smaller at its "
"edges.\n"
"- Drag it to the left or right side of the screen for half of it, to a "
"corner for a quarter, to the top for all of it.\n"
"- Hold Alt and press Tab to see what is open. Keep pressing Tab to move, "
"and let go of Alt to switch.\n"
"- Opening an app that is already open brings its window to the front.\n"
"\n"
"# Things that carry on by themselves\n"
"Updates, downloads, and the search for Wi-Fi networks and Bluetooth devices "
"run in the background. Music plays on when you close its window, a timer "
"behind another window still rings, and reminders and alarms warn you in any "
"app.\n",

/* 3 */
"# Windows and the screen\n"
"- Windows key: Start.\n"
"- Windows + an arrow: the window to a side, larger or smaller.\n"
"- Windows + Z: choose a place for the window.\n"
"- Windows + L: lock the screen.\n"
"- Alt + Tab: another window. With Shift, back the other way.\n"
"- Alt + F4: close the window.\n"
"- F11, or Alt + Enter: full screen, and back.\n"
"- PrtSc: a picture of the screen, in Pictures. With a USB stick in, it goes "
"on the stick.\n"
"\n"
"# In most apps\n"
"- Esc closes the app, or goes one step back.\n"
"- Tab goes to the next part of the window.\n"
"- Ctrl + C, Ctrl + X and Ctrl + V copy, cut and paste.\n"
"- Ctrl + F finds a word, Ctrl + S saves.\n"
"\n"
"# In games\n"
"A game that uses the mouse to look around hides the pointer. Esc or the "
"Windows key gives it back; a click in the game takes it again.\n"
"\n"
"# In the Terminal\n"
"- Tab finishes the name you are typing. Up and Down bring back earlier "
"commands.\n"
"- Ctrl + Shift + T opens a new tab, Ctrl + Tab goes to the next one.\n"
"- Ctrl + C stops a program.\n",

/* 4 */
"# What is built in\n"
"- Every day: File Manager, Text Editor, Notes, Reminders, Calendar, Clock, "
"Calculator and Images.\n"
"- Reminders understands how you say it: tomorrow 9:30, in 20 min, every day "
"8:00. The Calendar shows them.\n"
"- Music plays MP3 and WAV files, CDs and internet radio.\n"
"- Haven Code is for writing programs, Python runs them.\n"
"- Games: 2048, Tetris, Snake, Breakout, Pong, Minefield, Tic-Tac-Toe and "
"Memory. They remember your best scores.\n"
"\n"
"# App Library\n"
"The place to get more: DOOM, ClassiCube, Chess, Writer, Sheets, Slides, a "
"Video Player, Weather and others. A click installs one, and it comes in "
"Start. It needs the internet.\n"
"> app list\tthe same from the Terminal\n"
"> app install doom\tget an app\n"
"> app update\tbring your apps up to date\n"
"> app remove doom\tremove one, with what it saved\n"
"\n"
"# Faster or more beautiful\n"
"In DOOM, Castle 3D and 3D Tour, G opens the graphics settings, from Low to "
"Ultra. In ClassiCube they are under Esc > Options > Graphics options. If a "
"game is slow, choose Low.\n"
"\n"
"# Make your own\n"
"Apps can be written in Python or in C. How, and how to get yours in the App "
"Library, is at github.com/MGKFN/HavenDOS.\n",

/* 5 */
"# File Manager\n"
"- A double-click opens a file or a folder, a right-click shows what else you "
"can do with it.\n"
"- Hold Ctrl or Shift to choose several files, or press Ctrl+A for all of them. Then copy, cut or delete them together.\n"
"- Click Name, Kind or Size to sort. Type the start of a name to jump to it.\n"
"- What you delete goes to Trash. Put it back from there, or empty it.\n"
"- Zip files: right-click a file or folder to pack it, double-click a .zip to "
"look inside.\n"
"\n"
"# Text Editor\n"
"Ctrl+S saves, and Ctrl+Shift+S saves under another name. Long lines go on in the next row; Alt+Z turns that off and on. A right-click shows the rest.\n"
"\n"
"# From the Terminal\n"
"Each account has a folder of its own, HOME/<name>, and the Terminal starts "
"there. cd on its own goes back to it.\n"
"> ls\twhat is here\n"
"> cd docs\tinto a folder; cd .. goes up\n"
"> cat notes.txt\tshow a file\n"
"> edit notes.txt\topen it in the editor\n"
"> cp a.txt b.txt\tcopy; mv renames or moves, rm deletes\n"
"> find *.txt\tsearch this folder and everything in it\n"
"\n"
"# USB sticks\n"
"Plug one in and it shows up in File Manager. In the Terminal its folder is "
"/USB:\n"
"> ls /USB\twhat is on the stick\n"
"> cp notes.txt /USB/notes.txt\tcopy a file onto it\n"
"Sticks with FAT16 or FAT32 can be read and written. HavenDOS can read exFAT, "
"which most sticks over 32 GB have, but not write it.\n"
"\n"
"# Viruses\n"
"HavenDefender checks what is saved, opened and on a USB stick, and moves what is dangerous to quarantine. It is in Start, with a list of what it did. No scanner finds everything: only open files you trust.\n"
"> defender scan\tcheck the usual places\n"
"\n"
"# Disks\n"
"> disk\tevery disk and what is on it\n"
"> df\thow full the system disk is\n"
"Outside the installer, HavenDOS never writes to a disk of another system.\n",

/* 6 */
"# Wi-Fi\n"
"Click the Wi-Fi icon beside the clock, or open Settings > Network and "
"devices > Wi-Fi. Choose your network and type its password. HavenDOS joins "
"it by itself the next time.\n"
"It has drivers for the MediaTek MT7902, the Qualcomm Atheros QCA9377 and USB "
"sticks with a Realtek RTL8821CU. With another card, use one of the two ways "
"below.\n"
"\n"
"# A cable or a phone\n"
"- Nearly every wired network card works, and most USB network adapters.\n"
"- A phone on a USB cable works too. Turn on Personal Hotspot on an iPhone, "
"or USB tethering on Android. An iPhone asks whether to trust this computer: "
"tap Trust.\n"
"\n"
"# Bluetooth\n"
"Put the device in pairing mode and open Settings > Network and devices > "
"Bluetooth. Mice, keyboards, headphones and speakers can be paired, and "
"connect by themselves the next time. It works with the MT7902 card.\n"
"\n"
"# No internet?\n"
"> ifconfig\tthe address, and where it came from\n"
"> ifconfig dhcp\task the network for one again\n"
"> ping 1.1.1.1\tis the internet there?\n"
"> nslookup example.com\tare names found?\n"
"\n"
"# From the Terminal\n"
"> wget https://example.com/ page.htm\tdownload to a file\n"
"> radio rock\tfind radio stations; radio 1 plays the first\n",

/* 7 */
"# Commands\n"
"Type a command and press Enter. A few to begin with:\n"
"> neofetch\tthis computer and this HavenDOS\n"
"> system\tmemory, storage, network and devices\n"
"> open calc\topens an app\n"
"\n"
"# Putting commands together\n"
"> ls | grep TXT\tgives the output of one to the next\n"
"> dmesg | tail 20\tthe last twenty lines of the system's log\n"
"> echo hello > note.txt\tputs the output in a file\n"
"> echo again >> note.txt\tadds to the end of it\n"
"> save dmesg\tputs the output on a USB stick\n"
"\n"
"# Jobs: a command that runs behind\n"
"> ping 1.1.1.1 &\tthe & at the end makes it a job\n"
"> ps\tlists the open apps and jobs\n"
"> fg 3\tbrings number 3 to the front\n"
"> kill 3\tcloses it\n"
"\n"
"# Making it yours\n"
"> alias up=cd ..\tup now goes up a folder; unalias undoes it\n"
"> set NAME Kim\tthen $NAME means Kim\n"
"> ps1 \\w> \ta shorter prompt; ps1 reset undoes it\n"
"> color 10\tgreen text; color reset undoes it\n"
"Settings > System > Terminal has the prompt and the colours too.\n",

/* 8 */
"# Python\n"
"The Python app takes one line at a time. For a longer program, write it in "
"Haven Code as a .py file and press F5.\n"
"> python hello.py\truns it from the Terminal\n"
"\n"
"# The H language\n"
"H is HavenDOS's own programming language. h opens its prompt and h <file.h> "
"runs a program. In Haven Code, F5 runs it.\n"
"\n"
"# Scripts\n"
"A .bsh file is a list of commands, one on each line. It can use variables, "
"if/else/endif, while/endwhile, and input <name> to ask for something. Lines "
"that start with # are notes for yourself.\n"
"Make count.bsh with edit count.bsh and type:\n"
"> set i 1\tset does sums as well: $i+1\n"
"> while $i <= 3\n"
">   echo line $i\n"
">   set i $i+1\n"
"> endwhile\n"
"Then run count.bsh shows three lines.\n"
"\n"
"# Handy in scripts\n"
"> repeat 3 beep\truns a command a few times\n"
"> watch 2 mem\truns it again every two seconds\n"
"> timer selftest\thow long a command takes\n"
"> notify success Done\ta notification when something is ready\n",

/* 9 */
"# Settings\n"
"Five categories, and every change is saved at once. The quickest way to a "
"setting is to type it in Start.\n"
"- System: display, sound, power, startup, the Terminal, and about this PC.\n"
"- Personalization: the theme, the wallpaper, desktop icons, the "
"screensaver.\n"
"- Network and devices: Wi-Fi, Bluetooth, the network.\n"
"- Accounts and security: passwords, new accounts, who can do what.\n"
"- Updates and reset: new versions, and starting again (page 11).\n"
"\n"
"# Accounts\n"
"> users\tevery account and what it may do\n"
"> passwd\tchange your password\n"
"> lock\tlock the screen\n"
"Administrators can also:\n"
"> adduser sam pw123\tmake an account with a folder of its own\n"
"> deluser sam\tremove it; its files stay\n"
"Event Log > Sign-ins shows who signed in and when.\n"
"\n"
"# The built-in accounts\n"
"admin, bootos and guest come with every install and are hidden from the "
"sign-in screen. The passwords of admin and bootos are written in HavenDOS's "
"source, so anyone could know them. users marks them DEFAULT. Give them "
"passwords of your own with passwd admin and passwd bootos.\n",

/* 10 */
"# Installing\n"
"From the live session, open Install HavenDOS or type install.\n"
"- Beside Windows, HavenDOS makes a partition of its own and an entry in the "
"boot menu. It touches nothing else.\n"
"- For that it needs free space: in Windows, open Disk Management and choose "
"Shrink Volume. Then choose Restart, not Shut down.\n"
"- On a disk that you give it, it can use the whole disk.\n"
"- Nothing is written until you type the confirmation word.\n"
"\n"
"# Updating\n"
"Settings > Updates and reset > Updates looks for a new version, checks that "
"it is a real one, and installs it. Your files, settings and apps stay.\n"
"> update\tthe same from the Terminal\n"
"> rollback\tgo back to the version before\n"
"Without internet, put havendos.elf and update.inf from the release page in "
"the folder EFI/HAVENDOS/update of a USB stick. update finds them there.\n"
"\n"
"# If a new version does not start\n"
"After two failed starts HavenDOS brings back the previous version by itself. "
"You can also choose previous version in the boot menu.\n"
"\n"
"# Removing it\n"
"uninstall shows what it will undo, and does it only after you type the "
"confirmation word.\n",

/* 11 */
"# An app stops\n"
"HavenDOS says which app it was and closes it; the rest carries on. For an "
"app that does not close by itself:\n"
"> ps\tits number\n"
"> kill 3\tcloses number 3\n"
"\n"
"# Finding out what happened\n"
"Event Log has everything HavenDOS wrote down since it started. Its Problems "
"tab has only the lines that matter.\n"
"> dmesg | grep usb\tone subject, from the Terminal\n"
"> selftest\tthe built-in checks\n"
"\n"
"# The screen is wrong\n"
"> resolution reset\tthe normal size, even typed blind\n"
"A size that does not work goes back by itself after ten seconds.\n"
"\n"
"# Starting again\n"
"Settings > Updates and reset > Reset has three choices: only put the "
"settings back, remove apps and settings but keep your files and accounts, or "
"remove everything.\n"
"\n"
"# Telling us\n"
"Send a photo of the screen and the version (Settings > System > About) to "
"github.com/MGKFN/HavenDOS, under Issues.\n",
};

#define NPAGES ((int)(sizeof pages / sizeof pages[0]))

/* v0.9.19.5: the app, in pixels; 0 when there is no window for them */
#include "pxdoc.h"
static const char *guide_text(int i){ return pages[i]; }
int guide_px(void){
    static const char *names[NPAGES];
    for(int i=0;i<NPAGES;i++){
        const char *t=titles[i];
        for(const char *p=t; p[0]&&p[1]&&p[2]; p++) if(p[0]=='-'&&p[1]=='-'&&p[2]==' '){ t=p+3; break; }
        names[i]=t;
    }
    return px_reader("User Guide", names, 0, NPAGES, 0, guide_text, 0);
}

void cmd_guide_page(const char *arg){
    int start = (arg && arg[0]) ? atoi(arg) - 1 : 0;
    man_pages_view(titles, pages, NPAGES, start);
}

void cmd_guide(void){ cmd_guide_page(""); }
