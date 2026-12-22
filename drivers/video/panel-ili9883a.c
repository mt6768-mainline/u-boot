// SPDX-License-Identifier: GPL-2.0+
/*
 * Ilitek ILI9883A 720x1600 MIPI-DSI panel driver for U-Boot.
 *
 * Ported from the working Linux driver for the Motorola Moto G23 (penangf):
 * the vendor register sequence, the reset/regulator sequencing and both
 * display modes are taken over verbatim. The DSI plumbing follows the panel
 * uclass as used by the MediaTek DSI host (see panel-novatek-nt36672a.c).
 *
 *  AI-Generated port of the Linux ILI9883A LCM driver.
 *
 */

#include <backlight.h>
#include <dm.h>
#include <dm/device_compat.h>
#include <mipi_dsi.h>
#include <panel.h>
#include <asm/gpio.h>
#include <linux/delay.h>
#include <linux/errno.h>
#include <linux/kernel.h>
#include <linux/string.h>
#include <power/regulator.h>

#define ILI9883A_MAX_BRIGHTNESS 0x07ff
#define ILI9883A_DEFAULT_BRIGHTNESS 0x01ff

#define ILI9883A_LANES 4

struct ili9883a_priv {
	struct udevice *vsp;
	struct udevice *vsn;
	struct gpio_desc reset;
	struct mipi_dsi_device *dsi;
	u16 brightness;
	bool initialized;
};

static int ili9883a_dsi_write(struct udevice *dev, struct mipi_dsi_device *dsi,
			      const u8 *data, size_t len)
{
	ssize_t ret;

	if (!len)
		return -EINVAL;

	if (data[0] < 0xb0)
		ret = mipi_dsi_dcs_write_buffer(dsi, data, len);
	else
		ret = mipi_dsi_generic_write(dsi, data, len);

	if (ret < 0) {
		dev_err(dev, "DSI write 0x%02x (%zu bytes) failed: %zd\n",
			data[0], len, ret);
		return ret;
	}

	return 0;
}

/*
 * Write one entry of the vendor table. Relies on and returns through the
 * caller's "int ret".
 */
#define mipi_dsi_dcs_write_var_seq(_dev, _dsi, ...)             \
	do {                                                    \
		static const u8 __seq[] = { __VA_ARGS__ };      \
		ret = ili9883a_dsi_write((_dev), (_dsi), __seq, \
					 ARRAY_SIZE(__seq));    \
		if (ret)                                        \
			return ret;                             \
	} while (0)

static int ili9883a_reset(struct ili9883a_priv *priv)
{
	int ret;

	/*
	 * reset-gpios is GPIO_ACTIVE_LOW: 0 releases, 1 asserts reset.
	 * The sleeps are the upper bounds of the Linux usleep_range() calls
	 * (2-3 ms, 2-3 ms, 7-8 ms), mdelay() being millisecond granular.
	 */
	ret = dm_gpio_set_value(&priv->reset, 0);
	if (ret)
		return ret;
	mdelay(3);

	ret = dm_gpio_set_value(&priv->reset, 1);
	if (ret)
		return ret;
	mdelay(3);

	ret = dm_gpio_set_value(&priv->reset, 0);
	if (ret)
		return ret;
	mdelay(8);

	return 0;
}

static void ili9883a_disable_supplies(struct udevice *dev,
				      struct ili9883a_priv *priv)
{
	int ret;

	ret = regulator_set_enable(priv->vsn, false);
	if (ret)
		dev_warn(dev, "failed to disable vsn: %d\n", ret);

	ret = regulator_set_enable(priv->vsp, false);
	if (ret)
		dev_warn(dev, "failed to disable vsp: %d\n", ret);
}

static int ili9883a_init_sequence(struct udevice *dev,
				  struct mipi_dsi_device *dsi,
				  struct ili9883a_priv *priv)
{
	int ret;

	mdelay(15);

	ret = ili9883a_reset(priv);
	if (ret) {
		dev_err(dev, "failed to toggle reset GPIO: %d\n", ret);
		return ret;
	}

	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xFF, 0x98, 0x83, 0x01);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x00, 0x52);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x01, 0x37);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x08, 0x8E);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x09, 0x01);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x0A, 0xF7);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x16, 0x8E);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x17, 0x01);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x18, 0xF7);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x0C, 0x16);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x0D, 0x16);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x1A, 0x16);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x1B, 0x16);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x28, 0x8B);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x29, 0x54);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x2A, 0x8A);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x2B, 0x53);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xC3, 0x00);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x31, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x32, 0x02);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x33, 0x02);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x34, 0x22);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x35, 0x19);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x36, 0x1B);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x37, 0x1D);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x38, 0x1F);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x39, 0x11);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x3A, 0x13);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x3B, 0x15);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x3C, 0x17);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x3D, 0x09);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x3E, 0x0B);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x3F, 0x23);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x40, 0x06);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x41, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x42, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x43, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x44, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x45, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x46, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x47, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x48, 0x02);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x49, 0x02);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x4A, 0x22);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x4B, 0x18);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x4C, 0x1A);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x4D, 0x1C);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x4E, 0x1E);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x4F, 0x10);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x50, 0x12);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x51, 0x14);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x52, 0x16);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x53, 0x08);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x54, 0x0A);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x55, 0x23);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x56, 0x06);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x57, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x58, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x59, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x5A, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x5B, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x5C, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x61, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x62, 0x02);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x63, 0x23);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x64, 0x22);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x65, 0x16);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x66, 0x14);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x67, 0x12);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x68, 0x10);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x69, 0x1E);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x6A, 0x1C);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x6B, 0x1A);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x6C, 0x18);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x6D, 0x0A);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x6E, 0x08);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x6F, 0x02);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x70, 0x06);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x71, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x72, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x73, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x74, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x75, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x76, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x77, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x78, 0x02);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x79, 0x23);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x7A, 0x22);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x7B, 0x17);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x7C, 0x15);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x7D, 0x13);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x7E, 0x11);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x7F, 0x1F);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x80, 0x1D);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x81, 0x1B);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x82, 0x19);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x83, 0x0B);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x84, 0x09);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x85, 0x02);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x86, 0x06);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x87, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x88, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x89, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x8A, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x8B, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x8C, 0x07);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xFF, 0x98, 0x83, 0x02);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x01, 0x37);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x02, 0x09);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x06, 0x58);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x0A, 0x5B);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x0C, 0x00);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x0D, 0x20);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x0E, 0x6C);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x39, 0x05);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x3A, 0x20);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x3B, 0x6C);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x3C, 0xAA);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xF0, 0x05);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xF1, 0x53);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x4D, 0xCE);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x29, 0x48);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x2A, 0x48);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x40, 0x54);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xFF, 0x98, 0x83, 0x05);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x03, 0x00);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x04, 0x9A);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x69, 0x97);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x6A, 0x97);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x6D, 0x8D);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x73, 0x93);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x79, 0xC8);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x7F, 0xBC);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x66, 0x33);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x68, 0x3E);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xFF, 0x98, 0x83, 0x06);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x7B, 0x08);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xD9, 0x1F);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xC0, 0x40);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xC1, 0x16);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xFF, 0x98, 0x83, 0x08);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xE0, 0x00, 0x24, 0x32, 0x59, 0x84,
				   0x50, 0xBC, 0xEC, 0x12, 0x42, 0x95, 0x69,
				   0xA7, 0xDA, 0x08, 0xAA, 0x35, 0x64, 0x9C,
				   0xBE, 0xFE, 0xE9, 0x0D, 0x3B, 0x73, 0x3F,
				   0xA0, 0xD7, 0xEC);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xE1, 0x00, 0x24, 0x32, 0x59, 0x84,
				   0x50, 0xBC, 0xEC, 0x12, 0x42, 0x95, 0x69,
				   0xA7, 0xDA, 0x08, 0xAA, 0x35, 0x64, 0x9C,
				   0xBE, 0xFE, 0xE9, 0x0D, 0x3B, 0x73, 0x3F,
				   0xA0, 0xD7, 0xEC);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xFF, 0x98, 0x83, 0x0B);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x9A, 0x85);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x9B, 0x92);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x9C, 0x04);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x9D, 0x04);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x9E, 0x8B);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x9F, 0x8B);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xAA, 0x22);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xAB, 0xE0);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xFF, 0x98, 0x83, 0x0E);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x11, 0x4C);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x12, 0x02);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x13, 0x14);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x00, 0xA0);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xFF, 0x98, 0x83, 0x03);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x85, 0x40);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x86, 0x10);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x87, 0x10);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xAF, 0x18);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x88, 0xCC);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x89, 0xE5);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x8A, 0xED);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x8B, 0xE5);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x8C, 0x9B);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x8D, 0xBA);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x8E, 0x99);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x8F, 0xA7);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x90, 0xB2);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x91, 0xC5);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x92, 0xD5);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x93, 0xE6);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x94, 0xF6);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x95, 0xF6);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x96, 0x70);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x97, 0xAD);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x98, 0x93);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x99, 0xA0);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x9A, 0xA3);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x9B, 0xBD);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x9C, 0xCD);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x9D, 0xDD);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x9E, 0xEE);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x9F, 0xEE);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xAC, 0xFA);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xAD, 0xE0);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xAE, 0xD3);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xFF, 0x98, 0x83, 0x00);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x53, 0x24);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x55, 0x01);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x68, 0x05, 0x00);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0xFF, 0x98, 0x83, 0x00);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x35, 0x00);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x11);

	mdelay(120);
	mipi_dsi_dcs_write_var_seq(dev, dsi, 0x29);
	mdelay(10);

	return 0;
}

static int ili9883a_set_brightness(struct udevice *dev,
				   struct mipi_dsi_device *dsi, u16 brightness)
{
    /*
     * The panel expects the 11-bit brightness value sent as a 16-bit value big-endian
     * like the 0x51,0x01,0xff write at the end of the init table. U-Boot's legacy
     * mipi_dsi_dcs_set_display_brightness() sends it the other way round.
     */
	u8 payload[2] = { brightness >> 8, brightness & 0xff };
	ssize_t ret;

	ret = mipi_dsi_dcs_write(dsi, MIPI_DCS_SET_DISPLAY_BRIGHTNESS, payload,
				 sizeof(payload));
	if (ret < 0) {
		dev_err(dev, "failed to set brightness %#06x: %zd\n",
			brightness, ret);
		return ret;
	}

	return 0;
}

static int ili9883a_panel_set_backlight(struct udevice *dev, int percent)
{
	struct ili9883a_priv *priv = dev_get_priv(dev);
	u16 brightness;

	/* U-Boot panel API uses percentages plus BACKLIGHT_* sentinels. */
	if (percent == BACKLIGHT_DEFAULT)
		brightness = ILI9883A_DEFAULT_BRIGHTNESS;
	else if (percent == BACKLIGHT_OFF)
		brightness = 0;
	else if (percent >= BACKLIGHT_MIN && percent <= BACKLIGHT_MAX)
		brightness = DIV_ROUND_CLOSEST(
			percent * ILI9883A_MAX_BRIGHTNESS, BACKLIGHT_MAX);
	else
		return -EINVAL;

	/* The DSI host asks for a brightness before the panel is initialized. */
	priv->brightness = brightness;
	if (!priv->initialized)
		return 0;

	return ili9883a_set_brightness(dev, priv->dsi, brightness);
}

static int ili9883a_panel_enable_backlight(struct udevice *dev)
{
	struct ili9883a_priv *priv = dev_get_priv(dev);
	int ret;

	if (priv->initialized)
		return ili9883a_set_brightness(dev, priv->dsi,
					       priv->brightness);

	ret = regulator_set_enable(priv->vsp, true);
	if (ret) {
		dev_err(dev, "failed to enable vsp: %d\n", ret);
		return ret;
	}

	ret = regulator_set_enable(priv->vsn, true);
	if (ret) {
		dev_err(dev, "failed to enable vsn: %d\n", ret);
		goto err_powerdown;
	}

	ret = ili9883a_init_sequence(dev, priv->dsi, priv);
	if (ret) {
		dev_err(dev, "panel initialization failed: %d\n", ret);
		goto err_reset;
	}

	ret = ili9883a_set_brightness(dev, priv->dsi, priv->brightness);
	if (ret)
		goto err_reset;

	priv->initialized = true;
	return 0;

err_reset:
	/* Leave the panel in reset if the display could not be initialized. */
	dm_gpio_set_value(&priv->reset, 1);
err_powerdown:
	ili9883a_disable_supplies(dev, priv);
	return ret;
}

static const struct drm_display_mode ili9883a_modes[] = {
	{
		.clock = 139981, /* kHz */
		.hdisplay = 720,
		.hsync_start = 749,
		.hsync_end = 757,
		.htotal = 785,
		.vdisplay = 1600,
		.vsync_start = 2940,
		.vsync_end = 2942,
		.vtotal = 2972,
	},
	{
		.clock = 141017, /* kHz */
		.hdisplay = 720,
		.hsync_start = 749,
		.hsync_end = 757,
		.htotal = 785,
		.vdisplay = 1600,
		.vsync_start = 1964,
		.vsync_end = 1966,
		.vtotal = 1996,
	},
};

static int ili9883a_panel_get_modes(struct udevice *dev,
				    const struct drm_display_mode **modes)
{
	(void)dev;
	*modes = ili9883a_modes;

	return ARRAY_SIZE(ili9883a_modes);
}

static int ili9883a_panel_get_display_timing(struct udevice *dev,
					     struct display_timing *timing)
{
	/* Preferred 60 Hz mode from the Linux driver. Pixel clock is in Hz. */
	(void)dev;
	memset(timing, 0, sizeof(*timing));
	timing->pixelclock.typ = 139981000;
	timing->hactive.typ = 720;
	timing->hfront_porch.typ = 29;
	timing->hsync_len.typ = 8;
	timing->hback_porch.typ = 28;
	timing->vactive.typ = 1600;
	timing->vfront_porch.typ = 1340;
	timing->vsync_len.typ = 2;
	timing->vback_porch.typ = 30;

	return 0;
}

static int ili9883a_panel_of_to_plat(struct udevice *dev)
{
	struct ili9883a_priv *priv = dev_get_priv(dev);
	int ret;

	ret = device_get_supply_regulator(dev, "vsp-supply", &priv->vsp);
	if (ret) {
		dev_err(dev, "failed to get vsp regulator: %d\n", ret);
		return ret;
	}

	ret = device_get_supply_regulator(dev, "vsn-supply", &priv->vsn);
	if (ret) {
		dev_err(dev, "failed to get vsn regulator: %d\n", ret);
		return ret;
	}

	/* GPIO_ACTIVE_LOW is carried in the descriptor by gpio_request_by_name(). */
	ret = gpio_request_by_name(dev, "reset-gpios", 0, &priv->reset,
				   GPIOD_IS_OUT | GPIOD_IS_OUT_ACTIVE);
	if (ret) {
		dev_err(dev, "failed to get reset GPIO: %d\n", ret);
		return ret;
	}

	return 0;
}

static int ili9883a_panel_probe(struct udevice *dev)
{
	struct ili9883a_priv *priv = dev_get_priv(dev);
	struct mipi_dsi_panel_plat *plat = dev_get_plat(dev);
	struct mipi_dsi_device *dsi = plat->device;

	if (!dsi) {
		dev_err(dev, "DSI host did not provide a peripheral device\n");
		return -ENODEV;
	}

	/*
	 * Configure the DSI link. The host latches lanes, pixel format and mode
	 * flags when it powers up, which happens before enable_backlight(), so
	 * both the platform data and the DSI device have to be filled in here.
	 *
	 * Linux asks for MIPI_DSI_MODE_NO_EOT_PACKET, i.e. the host must not
	 * send End-Of-Transmission packets. mtk_dsi_rxtx_control() in this tree
	 * still carries the pre-fix inverted test ("DIS_EOT must be set to
	 * disable EOT", fixed in Linux by 5855d422a6f2), so leaving
	 * MIPI_DSI_MODE_EOT_PACKET clear is what actually sets DIS_EOT and
	 * keeps the porch delta at 0 - exactly what Linux master ends up
	 * programming for this panel.
	 */
	plat->lanes = ILI9883A_LANES;
	plat->format = MIPI_DSI_FMT_RGB888;
	plat->mode_flags = MIPI_DSI_MODE_VIDEO | MIPI_DSI_MODE_VIDEO_BURST |
			   MIPI_DSI_MODE_LPM | MIPI_DSI_CLOCK_NON_CONTINUOUS;

	dsi->lanes = plat->lanes;
	dsi->format = plat->format;
	dsi->mode_flags = plat->mode_flags;

	priv->dsi = dsi;
	priv->brightness = ILI9883A_DEFAULT_BRIGHTNESS;

	return mipi_dsi_attach(dsi);
}

static const struct panel_ops ili9883a_panel_ops = {
	.enable_backlight = ili9883a_panel_enable_backlight,
	.set_backlight = ili9883a_panel_set_backlight,
	.get_display_timing = ili9883a_panel_get_display_timing,
	.get_modes = ili9883a_panel_get_modes,
};

static const struct udevice_id ili9883a_panel_ids[] = {
	{ .compatible = "ilitek,ili9883a" },
	{}
};

U_BOOT_DRIVER(ili9883a_panel) = {
	.name = "panel-ili9883a",
	.id = UCLASS_PANEL,
	.of_match = ili9883a_panel_ids,
	.ops = &ili9883a_panel_ops,
	.of_to_plat = ili9883a_panel_of_to_plat,
	.probe = ili9883a_panel_probe,
	.plat_auto = sizeof(struct mipi_dsi_panel_plat),
	.priv_auto = sizeof(struct ili9883a_priv),
};
