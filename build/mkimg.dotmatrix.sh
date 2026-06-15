profile_dotmatrix() {
	profile_base
	title="DotMatrix"
	desc="Minimal dot-matrix system monitor appliance."
	profile_abbrev="dm"
	image_ext="iso"
	arch="x86_64"
	output_format="iso"
	hostname="dotmatrix"
	apkovl="genapkovl-dotmatrix.sh"
	modloop_sign=no
	kernel_cmdline="modloop_verify=no consoleblank=0"
	initfs_features="$initfs_features kms"
	apks="$apks
		linux-lts
		eudev
		agetty
		util-linux
		kbd
		avahi
		avahi-tools
		dbus
		linux-firmware-none
		linux-firmware-i915
		linux-firmware-amdgpu
		alpine-conf
		e2fsprogs-extra
		dosfstools
		sfdisk
		gptfdisk
		parted
		syslinux
		grub
		grub-bios
		grub-efi
		efibootmgr
		mkinitfs
		"
}
