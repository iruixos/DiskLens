# The scanner already passed the baseline build. Keep its bytes unchanged.
%global _build_id_links none
%global __os_install_post %{nil}
Name: disklens-admin
Version: @VERSION@
Release: 1
Summary: Optional read-only administrator scanner for DiskLens
License: MIT
URL: https://iruixos.com
ExclusiveArch: x86_64
Requires: systemd, polkit, dbus

%description
Scans protected folders on demand. Each scan requires authorization.

%install
mkdir -p "%{buildroot}"
cp -a "%{_sourcedir}/usr" "%{buildroot}/"

%files
%defattr(0644,root,root,0755)
%attr(0755,root,root) /usr/libexec/disklens-scan
/usr/lib/systemd/system/disklens-scan.service
/usr/share/dbus-1/system-services/com.iruixos.DiskLens1.service
/usr/share/dbus-1/system.d/com.iruixos.DiskLens1.conf
/usr/share/polkit-1/actions/com.iruixos.disklens.policy
%dir /usr/share/disklens
/usr/share/disklens/admin-version
%dir /usr/share/licenses/disklens-admin
%license /usr/share/licenses/disklens-admin/LICENSE
