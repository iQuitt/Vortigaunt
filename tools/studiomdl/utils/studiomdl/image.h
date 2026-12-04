/*
 * Vortigaunt: pictures other than 8-bit BMPs for studiomdl (24 and 32-bit BMP, PNG, TGA, JPEG),
 * brought down to the 256 colours of a studio model texture.
 */
#ifndef STUDIOMDL_IMAGE_H
#define STUDIOMDL_IMAGE_H

typedef struct
{
	int				width, height;				// after any shrinking
	int				sourcewidth, sourceheight;
	int				masked;						// see-through pixels went to index 255
	int				colors;						// distinct colours of the picture
	unsigned char	*pixels;					// rows top down, each (width + 3) & ~3 long
	unsigned char	*palette;					// 256 rgb
} image8_t;

// masked: 1 keeps index 255 for the pixels under half alpha, 0 ignores alpha, -1 does so only when the picture has some.
// maxbytes: the pixels and palette are shrunk by halves until they fit.
// Returns NULL, or why the picture could not be read.
const char *LoadImage8( const char *file, int masked, int maxbytes, image8_t *out );

// the colours of a picture to 8-bit: rgba is width * height * 4, top row first
void QuantizeImage( const unsigned char *rgba, int width, int height, int masked, image8_t *out );

#endif
