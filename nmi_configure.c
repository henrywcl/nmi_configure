#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/nmi.h>
#include <linux/workqueue.h>

/* =========================================================================
 * AMD Fire Range (Family 1Ah Model 44h) Register Definitions & Bitmasks
 * ========================================================================= */

/* 1. AGPIO6 PAD Control Register (Handles pin properties and trigger type) */
#define AMD_AGPIO6_PAD_CTRL_REG   0xfed81518ul

/* 2. SMI/NMI Routing Control Register (Routes the signal to SMI, NMI, or IRQ) */
#define AMD_SMI_CONTROL0_REG       0xfed802a0ul
#define AMD_AGPIO6_NMI_ROUTE_SHIFT 20          /* Control for GEVENT10 (Bits 21:20) */
#define AMD_ROUTE_TO_NMI_VAL       0x2         /* Binary '10' represents NMI Mode */

/* 3. SMI Status Register (Handles reading and clearing interrupt status) */
#define AMD_SMI_STATUS0_REG        0xfed80280ul
/* Updated for Fire Range: AGPIO6 corresponds to GEVENT10, which is Bit 10 (0x400) */
#define AMD_AGPIO6_GEVENT10_MASK   0x00000400ul 

static void __iomem *nmi_status_mmio = NULL;
static struct work_struct cls_nmi_work;

/* =========================================================================
 * Async your work Workqueue (Your core NMI Dump business logic)
 * ========================================================================= */
static void cls_nmi_hook(struct work_struct *work)
{
    printk(KERN_INFO "[cls_nmi_configure] Starting CLS OEM process Hook via workqueue...\n");
    /* Place your work here*/
    /* ... */
}

/* =========================================================================
 * Interrupt Status Clear Function
 * ========================================================================= */
static void clear_nmi_events(void)
{
    if (nmi_status_mmio) {
        /* smistatus0 is Read/Write-1-to-clear per the AMD PPR manual. */
        /* Writing 1 to Bit 10 clears the AGPIO6 generated interrupt. */
        iowrite32(AMD_AGPIO6_GEVENT10_MASK, nmi_status_mmio);
    }
}

/* =========================================================================
 * NMI Handler (Invoked directly by Vector 2 exception, bypassing normal IRQ disables)
 * ========================================================================= */
static int cls_nmi_configure_handler(unsigned int val, struct pt_regs *regs)
{
    u32 status;

    if (!nmi_status_mmio)
        return NMI_DONE;

    /* Read the current SMI/NMI status register state */
    status = ioread32(nmi_status_mmio);
    /* Verify if this specific NMI was tripped by AGPIO6 (Bit 10) */
    if (status & AMD_AGPIO6_GEVENT10_MASK) {
        //printk(KERN_ALERT "[cls_nmi_configure] BMC NMI Signal Detected (AGPIO6/GEVENT10 triggered)!\n");
        /* 2. FORCE PRINT the exact hardware state into dmesg for troubleshooting */
        printk(KERN_ALERT "[cls_nmi_configure] NMI INTERRUPT TRIGGERED by BMC FM_BMC_NMI_N! Raw smistatus0 (0xfed80280) = 0x%08x\n", status);        
        
        /* 1. Clear hardware status immediately to prevent infinite NMI re-entry */
        //clear_nmi_events();

        /* Clear the status per your PPR guide */
        iowrite32(status, nmi_status_mmio); /* Write back whatever we read to try clearing all active bits */
        
        /* 2. Schedule work to handle file operations in process context */
        schedule_work(&cls_nmi_work);
        nmi_panic();
        
        return NMI_HANDLED; /* Inform the kernel that this NMI has been processed */
    }

    return NMI_DONE;
}


/* =========================================================================
 * Driver Initialization Entry (Forces hardware config override)
 * ========================================================================= */
static int __init cls_nmi_configure_init(void)
{
    void __iomem *agpio6_pad_ctrl = NULL;
    void __iomem *smicontrol0 = NULL;
    u32 reg_val;
    int retval;

    printk(KERN_INFO "[cls_nmi_configure] Initializing cls_nmi_configure Driver for AMD Fire Range Platform...\n");

    /* ---------------------------------------------------------------------
     * Step 1: Configure AGPIO6 physical pad properties
     * Configuration: Input Mode + Pull-up Enabled + Falling Edge Triggered
     * --------------------------------------------------------------------- */
    agpio6_pad_ctrl = ioremap(AMD_AGPIO6_PAD_CTRL_REG, 4);
    if (!agpio6_pad_ctrl) {
        printk(KERN_ERR "[cls_nmi_configure] Failed to ioremap AGPIO6 PAD CTRL register!\n");
        return -ENOMEM;
    }

    reg_val = ioread32(agpio6_pad_ctrl);
    
    reg_val &= ~(1 << 23);       /* outputenable = 0 (Set to Input mode to receive BMC signal) */
    reg_val &= ~(1 << 21);       /* pulldownenable = 0 (Disable internal pull-down) */
    reg_val |=  (1 << 20);       /* pullupenable = 1 (Enable internal pull-up) */
    
    reg_val |=  (0x3 << 11);     /* interruptenable_1_0 = 11 (Enable interrupt logging and delivery) */
    reg_val &= ~(1 << 8);        /* leveltrig = 0 (Configure as Edge Triggered) */
    
    reg_val &= ~(0x3 << 9);      /* Clear old activelevel configuration bits */
    reg_val |=  (0x1 << 9);       /* activelevel = 01 (Translates to Falling Edge in edge-triggered mode) */

    iowrite32(reg_val, agpio6_pad_ctrl);
    iounmap(agpio6_pad_ctrl);
    printk(KERN_INFO "[cls_nmi_configure] Hard-configured AGPIO6 pad to Falling-Edge input mode.\n");

    /* ---------------------------------------------------------------------
     * Step 2: Route GEVENT10 (AGPIO6) internally to the Hardware NMI line
     * --------------------------------------------------------------------- */
    smicontrol0 = ioremap(AMD_SMI_CONTROL0_REG, 4);
    if (!smicontrol0) {
        printk(KERN_ERR "[cls_nmi_configure] Failed to ioremap SMI CONTROL0 register!\n");
        return -ENOMEM;
    }

    reg_val = ioread32(smicontrol0);
    /* Clear old configuration bits at Bits 21:20 */
    reg_val &= ~(0x3 << AMD_AGPIO6_NMI_ROUTE_SHIFT);     
    /* Set to binary '10' to select native hardware NMI routing */
    reg_val |=  (AMD_ROUTE_TO_NMI_VAL << AMD_AGPIO6_NMI_ROUTE_SHIFT); 
    
    iowrite32(reg_val, smicontrol0);
    iounmap(smicontrol0);
    printk(KERN_INFO "[cls_nmi_configure] Routed GEVENT10 (AGPIO6) internally to Hardware NMI line.\n");

    /* ---------------------------------------------------------------------
     * Step 3: Map the status register and attach to the Linux NMI subsystem
     * --------------------------------------------------------------------- */
    nmi_status_mmio = ioremap(AMD_SMI_STATUS0_REG, 4);
    if (!nmi_status_mmio) {
        printk(KERN_ERR "[cls_nmi_configure] Failed to ioremap SMI STATUS0 register!\n");
        return -ENOMEM;
    }

    /* Flush out any residual or stale hardware interrupt states before hook */
    clear_nmi_events(); 

    /* Register to the Linux kernel's NMI_UNKNOWN exception chain */
    retval = register_nmi_handler(NMI_UNKNOWN, cls_nmi_configure_handler, 0, "cls_nmi_configure");
    if (retval) {
        printk(KERN_ERR "[cls_nmi_configure] Critical: Can't register NMI handler! Error: %d\n", retval);
        iounmap(nmi_status_mmio);
        return retval;
    }

    /* Instantiate your asynchronous RAM Dump task */
    INIT_WORK(&cls_nmi_work, cls_nmi_hook);
    
    printk(KERN_INFO "[cls_nmi_configure] Driver successfully armed and listening to BMC NMI pulses.\n");
    return 0;
}

/* =========================================================================
 * Driver Unload Exit
 * ========================================================================= */
static void __exit cls_nmi_configure_exit(void)
{
    /* Unregister NMI handler from exception chain */
    unregister_nmi_handler(NMI_UNKNOWN, "cls_nmi_configure");
    
    /* Synchronously cancel pending work and wait for ongoing dump loops to finish */
    cancel_work_sync(&cls_nmi_work);
    
    if (nmi_status_mmio) {
        iounmap(nmi_status_mmio);
    }
    
    printk(KERN_INFO "[cls_nmi_configure] Driver safely unloaded.\n");
}

module_init(cls_nmi_configure_init);
module_exit(cls_nmi_configure_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Diag/BMC Team");
MODULE_DESCRIPTION("CLS NMI Configure Driver for AMD Fire Range Platform");