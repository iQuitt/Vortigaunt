/*
 * Vortigaunt: pictures other than 8-bit BMPs for studiomdl, brought down to 256 colours by median cut.
 * stb_image (public domain / MIT) reads them.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#define STBI_ONLY_TGA
#define STBI_ONLY_JPEG
#define STBI_FAILURE_USERMSG
#include "stb_image.h"

#include "image.h"

typedef struct
{
	unsigned int	rgb;		// 0 marks an empty slot when count is 0
	unsigned int	count;
	int				index;		// palette entry
} colorslot_t;

typedef struct
{
	colorslot_t		*slots;
	unsigned int	mask;
	int				used;
} colortable_t;

static unsigned int HashColor( unsigned int rgb )
{
	rgb ^= rgb >> 13;
	rgb *= 0x5bd1e995u;
	rgb ^= rgb >> 15;
	return rgb;
}

static colorslot_t *FindColor( colortable_t *table, unsigned int rgb )
{
	unsigned int i = HashColor( rgb ) & table->mask;
	while (table->slots[i].count && table->slots[i].rgb != rgb)
		i = (i + 1) & table->mask;
	return &table->slots[i];
}

static int sortaxis;

static int CompareAxis( const void *a, const void *b )
{
	int ca = (((const colorslot_t *)a)->rgb >> (sortaxis * 8)) & 255;
	int cb = (((const colorslot_t *)b)->rgb >> (sortaxis * 8)) & 255;
	return ca - cb;
}

typedef struct
{
	int		start, end;		// in the colour list
	double	spread;			// weighted squared spread along its widest axis
	int		axis;
} colorbox_t;

static void MeasureBox( colorslot_t *colors, colorbox_t *box )
{
	double	sum[3] = { 0, 0, 0 }, square[3] = { 0, 0, 0 }, weight = 0;
	int		i, a;

	for (i = box->start; i < box->end; i++)
	{
		for (a = 0; a < 3; a++)
		{
			double c = (colors[i].rgb >> (a * 8)) & 255;
			sum[a] += c * colors[i].count;
			square[a] += c * c * colors[i].count;
		}
		weight += colors[i].count;
	}
	box->spread = -1;
	box->axis = 0;
	if (box->end - box->start < 2)
		return;
	for (a = 0; a < 3; a++)
	{
		double spread = square[a] - sum[a] * sum[a] / weight;
		if (spread > box->spread)
		{
			box->spread = spread;
			box->axis = a;
		}
	}
}

static int Nearest( const unsigned char *palette, int count, int r, int g, int b )
{
	int i, best = 0, bestdistance = 0x7fffffff;
	for (i = 0; i < count; i++)
	{
		int dr = palette[i * 3] - r, dg = palette[i * 3 + 1] - g, db = palette[i * 3 + 2] - b;
		int distance = dr * dr * 3 + dg * dg * 4 + db * db * 2;
		if (distance < bestdistance)
		{
			bestdistance = distance;
			best = i;
		}
	}
	return best;
}

void QuantizeImage( const unsigned char *rgba, int width, int height, int masked, image8_t *out )
{
	int				pixels = width * height, stride = (width + 3) & ~3;
	int				most = masked ? 255 : 256;
	int				i, x, y, count, boxes, pass;
	colortable_t	table;
	colorslot_t		*colors;
	colorbox_t		box[256];

	table.mask = 1;
	while (table.mask < (unsigned int)pixels * 2)
		table.mask <<= 1;
	table.slots = calloc( table.mask, sizeof( colorslot_t ) );
	table.mask--;
	table.used = 0;

	for (i = 0; i < pixels; i++)
	{
		const unsigned char *p = rgba + i * 4;
		colorslot_t *slot;
		if (masked && p[3] < 128)
			continue;
		slot = FindColor( &table, p[0] | (p[1] << 8) | (p[2] << 16) );
		if (!slot->count)
		{
			slot->rgb = p[0] | (p[1] << 8) | (p[2] << 16);
			table.used++;
		}
		slot->count++;
	}

	colors = malloc( (table.used + 1) * sizeof( colorslot_t ) );
	for (i = 0, count = 0; i <= (int)table.mask; i++)
		if (table.slots[i].count)
			colors[count++] = table.slots[i];

	out->colors = count;
	out->palette = calloc( 768, 1 );
	out->pixels = calloc( stride * height, 1 );
	out->masked = masked;

	if (count <= most)
	{
		// few enough: every colour as it is
		for (i = 0; i < count; i++)
		{
			out->palette[i * 3] = colors[i].rgb & 255;
			out->palette[i * 3 + 1] = (colors[i].rgb >> 8) & 255;
			out->palette[i * 3 + 2] = (colors[i].rgb >> 16) & 255;
		}
		boxes = count;
	}
	else
	{
		// median cut: the box spread most along an axis is halved by weight there
		box[0].start = 0;
		box[0].end = count;
		MeasureBox( colors, &box[0] );
		boxes = 1;
		while (boxes < most)
		{
			int split = -1, middle;
			double weight = 0, half = 0;
			for (i = 0; i < boxes; i++)
				if (box[i].spread > 0 && (split < 0 || box[i].spread > box[split].spread))
					split = i;
			if (split < 0)
				break;
			sortaxis = box[split].axis;
			qsort( colors + box[split].start, box[split].end - box[split].start, sizeof( colorslot_t ), CompareAxis );
			for (i = box[split].start; i < box[split].end; i++)
				weight += colors[i].count;
			for (middle = box[split].start; middle < box[split].end - 1; middle++)
			{
				half += colors[middle].count;
				if (half >= weight / 2)
					break;
			}
			middle++;
			box[boxes].start = middle;
			box[boxes].end = box[split].end;
			box[split].end = middle;
			MeasureBox( colors, &box[split] );
			MeasureBox( colors, &box[boxes] );
			boxes++;
		}
		for (i = 0; i < boxes; i++)
		{
			double sum[3] = { 0, 0, 0 }, weight = 0;
			int j, a;
			for (j = box[i].start; j < box[i].end; j++)
			{
				for (a = 0; a < 3; a++)
					sum[a] += (double)((colors[j].rgb >> (a * 8)) & 255) * colors[j].count;
				weight += colors[j].count;
			}
			for (a = 0; a < 3; a++)
				out->palette[i * 3 + a] = (unsigned char)(sum[a] / weight + 0.5);
		}
		// two rounds of moving each entry to the middle of the colours nearest it
		for (pass = 0; pass < 2; pass++)
		{
			double sum[256][3];
			double weight[256];
			memset( sum, 0, sizeof( sum ) );
			memset( weight, 0, sizeof( weight ) );
			for (i = 0; i < count; i++)
			{
				int r = colors[i].rgb & 255, g = (colors[i].rgb >> 8) & 255, b = (colors[i].rgb >> 16) & 255;
				int n = Nearest( out->palette, boxes, r, g, b );
				sum[n][0] += (double)r * colors[i].count;
				sum[n][1] += (double)g * colors[i].count;
				sum[n][2] += (double)b * colors[i].count;
				weight[n] += colors[i].count;
			}
			for (i = 0; i < boxes; i++)
				if (weight[i] > 0)
				{
					out->palette[i * 3] = (unsigned char)(sum[i][0] / weight[i] + 0.5);
					out->palette[i * 3 + 1] = (unsigned char)(sum[i][1] / weight[i] + 0.5);
					out->palette[i * 3 + 2] = (unsigned char)(sum[i][2] / weight[i] + 0.5);
				}
		}
	}

	for (i = 0; i < count; i++)
	{
		colorslot_t *slot = FindColor( &table, colors[i].rgb );
		slot->index = Nearest( out->palette, boxes, colors[i].rgb & 255, (colors[i].rgb >> 8) & 255, (colors[i].rgb >> 16) & 255 );
	}
	if (masked)
	{
		// the engine draws index 255 of a masked texture see-through; blue is what tools show there
		out->palette[255 * 3] = 0;
		out->palette[255 * 3 + 1] = 0;
		out->palette[255 * 3 + 2] = 255;
	}
	for (y = 0; y < height; y++)
		for (x = 0; x < width; x++)
		{
			const unsigned char *p = rgba + (y * width + x) * 4;
			if (masked && p[3] < 128)
				out->pixels[y * stride + x] = 255;
			else
				out->pixels[y * stride + x] = (unsigned char)FindColor( &table, p[0] | (p[1] << 8) | (p[2] << 16) )->index;
		}

	free( colors );
	free( table.slots );
}

// half the size, each pixel the average of the ones it covers, colour weighted by alpha
static unsigned char *Shrink( const unsigned char *rgba, int width, int height, int *newwidth, int *newheight )
{
	int w = (width + 1) / 2, h = (height + 1) / 2, x, y;
	unsigned char *out = malloc( w * h * 4 );
	for (y = 0; y < h; y++)
		for (x = 0; x < w; x++)
		{
			double sum[4] = { 0, 0, 0, 0 };
			int dx, dy, a;
			for (dy = 0; dy < 2; dy++)
				for (dx = 0; dx < 2; dx++)
				{
					int sx = x * 2 + dx < width ? x * 2 + dx : width - 1;
					int sy = y * 2 + dy < height ? y * 2 + dy : height - 1;
					const unsigned char *p = rgba + (sy * width + sx) * 4;
					double alpha = p[3] / 255.0 + 1e-6;
					for (a = 0; a < 3; a++)
						sum[a] += p[a] * alpha;
					sum[3] += alpha;
				}
			for (a = 0; a < 3; a++)
				out[(y * w + x) * 4 + a] = (unsigned char)(sum[a] / sum[3] + 0.5);
			out[(y * w + x) * 4 + 3] = (unsigned char)(sum[3] / 4 * 255 + 0.5);
		}
	*newwidth = w;
	*newheight = h;
	return out;
}

const char *LoadImage8( const char *file, int masked, int maxbytes, image8_t *out )
{
	int				width, height, channels, i;
	unsigned char	*rgba;

	memset( out, 0, sizeof( *out ) );
	rgba = stbi_load( file, &width, &height, &channels, 4 );
	if (!rgba)
		return stbi_failure_reason();
	out->sourcewidth = width;
	out->sourceheight = height;

	if (masked > 0)
	{
		// a masked picture without see-through pixels marks them pure blue, as 8-bit ones do
		int seethrough = 0;
		for (i = 0; i < width * height && !seethrough; i++)
			seethrough = rgba[i * 4 + 3] < 128;
		for (i = 0; i < width * height && !seethrough; i++)
			if (rgba[i * 4] == 0 && rgba[i * 4 + 1] == 0 && rgba[i * 4 + 2] == 255)
				rgba[i * 4 + 3] = 0;
	}
	if (masked < 0)
	{
		masked = 0;
		for (i = 0; i < width * height && !masked; i++)
			if (rgba[i * 4 + 3] < 128)
				masked = 1;
	}
	while ((((width + 3) & ~3) * height + 768 > maxbytes) && (width > 8 || height > 8))
	{
		int w, h;
		unsigned char *smaller = Shrink( rgba, width, height, &w, &h );
		stbi_image_free( rgba );
		rgba = smaller;
		width = w;
		height = h;
	}

	QuantizeImage( rgba, width, height, masked, out );
	out->width = width;
	out->height = height;
	stbi_image_free( rgba );
	return NULL;
}
