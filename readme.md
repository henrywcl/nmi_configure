1. NMI Routing:
AGPIO6 -- CPU -- APIC -- Linux NMI handler
BMC assert NMI -> Linux NMI --> kernel panic --> kdump --> vmcore

2. insmod nmi_configure.ko

3. NMI trigger from BMC:
. openbmc-utils.sh
setup_gpio FM_BMC_NMI GPIOO3 out 0
sleep 0.2
setup_gpio FM_BMC_NMI GPIOO3 out 1
4. cat /proc/interrupts|grep -i nmi

'''
journalctl -f
Jun 25 13:45:51 localhost.localdomain kernel: [cls_nmi_configure] Initializing cls_nmi_configure Driver for AMD Fire Range Platform...
Jun 25 13:45:51 localhost.localdomain kernel: [cls_nmi_configure] Hard-configured AGPIO6 pad to Falling-Edge input mode.
Jun 25 13:45:51 localhost.localdomain kernel: [cls_nmi_configure] Routed GEVENT10 (AGPIO6) internally to Hardware NMI line.
Jun 25 13:45:51 localhost.localdomain kernel: [cls_nmi_configure] Driver successfully armed and listening to BMC NMI pulses.
Jun 25 13:47:33 localhost.localdomain kernel: [cls_nmi_configure] NMI INTERRUPT TRIGGERED by BMC FM_BMC_NMI_N! Raw smistatus0 (0xfed80280) = 0x00000400
Jun 25 13:47:33 localhost.localdomain kernel: [cls_nmi_configure] Starting CLS OEM process Hook via workqueue...
'''
