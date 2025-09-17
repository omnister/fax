
// a fax processing script.  Takes a photo with lots of lighting variation, paper shading, etc
// and creates a crisp line drawing.  Blurs the image, offsets the blurred image and then compares
// to the original to find high frequency marks. Then optionally blurs the output to smooth the result

// memdjpeg - A super simple example of how to decode a jpeg in memory
// Kenneth Finnegan, 2012, blog.thelifeofkenneth.com
//
// After installing jpeglib, compile with:
// cc memdjpeg.c -ljpeg -o memdjpeg
//
// Run with:
// ./fax filename.jpg 
// produces filename.pgm

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/stat.h>
#include <string.h>

#include <jpeglib.h>
#define MAXFILE 256	// maximum output file size string

#define PBMASCII	"P1"	// b&w bit map in ascii
#define PBMRAW		"P4"	// binary format
#define PGMASCII	"P2"	// grey scale image in ascii
#define PGMRAW		"P5"	// binary format
#define PPMASCII	"P3"	// color image in ascii
#define PPMRAW		"P6"	// binary format


char *progname=NULL;
int radius=10;
int offset=10;
int sradius=1;
int verbose=0;
int dogif=0;
char outfile[MAXFILE+10];
char giffile[MAXFILE+10];
char cmd[4*MAXFILE];

void xblur(unsigned char *pgm_buffer, unsigned char *blur_buffer, int width, int height, int radius);
void blur(unsigned char *pgm_buffer, unsigned char *blur_buffer, int width, int height);
void fblur(unsigned char *pgm_buffer, unsigned char *blur_buffer, int width, int height, int radius);
unsigned char look(unsigned char *buffer, int x, int y, int maxw, int maxh);

void usage(void) {
    fprintf(stderr, "%s [options] <file>.jpg\n", progname);
    fprintf(stderr, "Takes a jpeg file and produces a black and white output file: <file>.pgm.\n");
    fprintf(stderr, "The algorithm blurs the original image, and offsets it to produce a\n");
    fprintf(stderr, "dynamic threshold.  The results are very resistant to paper wrinkles,\n");
    fprintf(stderr, "stains, shadows and  uneven lighting.\n");
    fprintf(stderr, "\t-b<blur_radius>;  (default \"%d\")\n", radius);
    fprintf(stderr, "\t-g; create gif file using pamtogif utility (default \"%d\")\n", dogif);
    fprintf(stderr, "\t-o<offset>;  (default \"%d\")\n", offset);
    fprintf(stderr, "\t-s<smooth_radius>; output smoothing (default \"%d\")\n", sradius);
    fprintf(stderr, "\t-v; verbose output, output blur and input pgm files(default \"%d\")\n", verbose);
}

// fax - b < blur_radius > -o < offset > -s(smoothing) -v foo.jpg;

int main(int argc, char *argv[])
{
    int rc, i, j;
    int debug=0;
    char *cp;

    progname=argv[0];

    // Variables for the source jpg
    struct stat file_info;
    unsigned long jpg_size;
    unsigned char *jpg_buffer;

    // Variables for the decompressor itself
    struct jpeg_decompress_struct cinfo;
    struct jpeg_error_mgr jerr;

    // Variables for the output buffer, and how long each row is
    unsigned long bmp_size;
    unsigned char *bmp_buffer;
    int row_stride, width, height, pixel_size;

    int opt;

     while ((opt=getopt(argc, argv, "b:go:s:v")) != -1) {
        switch (opt) {
        case 'b': 
            radius=atoi(optarg);
            break;
        case 'g': 
	    dogif++;
            break;
        case 'o': 
            offset=atoi(optarg);
            break;
        case 's':
            sradius=atoi(optarg);
            break;
        case 'v':
            verbose++;
            break;
	default:
	    usage();
	    exit(1);
	}
    }

    if (optind >= argc) {
	usage();
        exit(EXIT_FAILURE);
    }

    // Load the jpeg data from a file into a memory buffer for 
    // the purpose of this demonstration.
    if (stat(argv[optind], &file_info)) {
	fprintf(stderr, "FAILED to stat source jpg\n");
	exit(EXIT_FAILURE);
    }

    strncpy(outfile, argv[optind],MAXFILE);
    // printf("optind: %s\n", argv[optind]);
    // printf("outfile: %s\n", outfile);

    // strip jpg, jpeg from input file name
    if ((cp = strstr(outfile, ".jpg")) != NULL) {
        *cp = '\0';
    }
    if ((cp = strstr(outfile, ".jpeg")) != NULL) {
        *cp = '\0';
    }

    strncpy(giffile, outfile,MAXFILE);

    strncat(outfile, ".pgm", MAXFILE);
    strncat(giffile, ".gif", MAXFILE);

    // printf("outfile: %s\n", outfile);
    // printf("giffile: %s\n", giffile);

    jpg_size = file_info.st_size;
    jpg_buffer = (unsigned char *) malloc(jpg_size + 100);


    int fd = open(argv[optind], O_RDONLY);
    i = 0;
    while (i < jpg_size) {
	rc = read(fd, jpg_buffer + i, jpg_size - i);
	if (debug) fprintf(stderr, "Input: Read %d/%lu bytes\n", rc, jpg_size - i);
	i += rc;
    }
    close(fd);

    if (debug) fprintf(stderr, "Proc: Create Decompress struct\n");
    // Allocate a new decompress struct, with the default error handler.
    // The default error handler will exit() on pretty much any issue,
    // so it's likely you'll want to replace it or supplement it with
    // your own.
    cinfo.err = jpeg_std_error(&jerr);
    jpeg_create_decompress(&cinfo);


    if (debug) fprintf(stderr, "Proc: Set memory buffer as source\n");
    // Configure this decompressor to read its data from a memory 
    // buffer starting at unsigned char *jpg_buffer, which is jpg_size
    // long, and which must contain a complete jpg already.
    //
    // If you need something fancier than this, you must write your 
    // own data source manager, which shouldn't be too hard if you know
    // what it is you need it to do. See jpeg-8d/jdatasrc.c for the 
    // implementation of the standard jpeg_mem_src and jpeg_stdio_src 
    // managers as examples to work from.
    jpeg_mem_src(&cinfo, jpg_buffer, jpg_size);


    if (debug) fprintf(stderr, "Proc: Read the JPEG header\n");
    // Have the decompressor scan the jpeg header. This won't populate
    // the cinfo struct output fields, but will indicate if the
    // jpeg is valid.
    rc = jpeg_read_header(&cinfo, TRUE);

    if (rc != 1) {
	fprintf(stderr,"File does not seem to be a normal JPEG\n");
	exit(EXIT_FAILURE);
    }

    if (debug) fprintf(stderr, "Proc: Initiate JPEG decompression\n");
    // By calling jpeg_start_decompress, you populate cinfo
    // and can then allocate your output bitmap buffers for
    // each scanline.
    jpeg_start_decompress(&cinfo);

    width = cinfo.output_width;
    height = cinfo.output_height;
    pixel_size = cinfo.output_components;

    if (debug) fprintf(stderr, "Proc: Image is %d by %d with %d components\n",
	   width, height, pixel_size);

    bmp_size = width * height * pixel_size;
    bmp_buffer = (unsigned char *) malloc(bmp_size);

    // The row_stride is the total number of bytes it takes to store an
    // entire scanline (row). 
    row_stride = width * pixel_size;


    if (debug) fprintf(stderr, "Proc: Start reading scanlines\n");

    // Now that you have the decompressor entirely configured, it's time
    // to read out all of the scanlines of the jpeg.
    //
    // By default, scanlines will come out in RGBRGBRGB...  order, 
    // but this can be changed by setting cinfo.out_color_space
    //
    // jpeg_read_scanlines takes an array of buffers, one for each scanline.
    // Even if you give it a complete set of buffers for the whole image,
    // it will only ever decompress a few lines at a time. For best 
    // performance, you should pass it an array with cinfo.rec_outbuf_height
    // scanline buffers. rec_outbuf_height is typically 1, 2, or 4, and 
    // at the default high quality decompression setting is always 1.
    while (cinfo.output_scanline < cinfo.output_height) {
	unsigned char *buffer_array[1];
	buffer_array[0] =
	    bmp_buffer + (cinfo.output_scanline) * row_stride;
	jpeg_read_scanlines(&cinfo, buffer_array, 1);

    }
    if (debug) fprintf(stderr, "Proc: Done reading scanlines\n");


    // Once done reading *all* scanlines, release all internal buffers,
    // etc by calling jpeg_finish_decompress. This lets you go back and
    // reuse the same cinfo object with the same settings, if you
    // want to decompress several jpegs in a row.
    //
    // If you didn't read all the scanlines, but want to stop early,
    // you instead need to call jpeg_abort_decompress(&cinfo)
    jpeg_finish_decompress(&cinfo);

    // At this point, optionally go back and either load a new jpg into
    // the jpg_buffer, or define a new jpeg_mem_src, and then start 
    // another decompress operation.

    // Once you're really really done, destroy the object to free everything
    jpeg_destroy_decompress(&cinfo);
    // And free the input buffer
    free(jpg_buffer);


    // At this point the image data is in the bmp_buffer array
    // as left to right, top to bottom, RGB triples of bytes.

    int r, g, b, n;
    char buf[1024];

    // grey scale buffer
    unsigned char *pgm_buffer;
    long pgm_size;

    pgm_size = width * height;
    pgm_buffer = (unsigned char *) malloc(pgm_size);

    // blurred buffer
    unsigned char *blur_buffer;
    long blur_size;

    blur_size = pgm_size;
    blur_buffer = (unsigned char *) malloc(pgm_size);

    // output buffer
    unsigned char *out_buffer;
    long out_size;

    out_size = pgm_size;
    out_buffer = (unsigned char *) malloc(pgm_size);

    // scan through the image and convert it to greyscale
    n = 0;
    for (j = 0; j < height; j++) {
	for (i = 0; i < width; i++) {
	    r = bmp_buffer[j * width * 3 + 3 * i + 0];
	    g = bmp_buffer[j * width * 3 + 3 * i + 1];
	    b = bmp_buffer[j * width * 3 + 3 * i + 2];
	    pgm_buffer[n++] = (r + g + b) / 3;
	}
    }

    // write it out

    if (verbose) {
	fd = open("input.pgm", O_CREAT | O_WRONLY, 0666);
	rc = sprintf(buf, "%s %d %d 255\n", PGMRAW, width, height);
	write(fd, buf, rc);		// Write the PPM image header before data
	write(fd, pgm_buffer, pgm_size);	// Write out all RGB pixel data
	close(fd);
    }

    fblur(pgm_buffer, blur_buffer, width, height, radius);


    // add offset to blur image, 255=white, 0=black
    int val;
    for (j = 0; j < height; j++) {
	for (i = 0; i < width; i++) {
	    val = blur_buffer[j * width + i];
	    val -= offset;
	    if (val < 0)
		val = 0;
	    if (val > 255)
		val = 255;
	    blur_buffer[j * width + i] = val;
	}
    }

    if (verbose) {
	fd = open("blur.pgm", O_CREAT | O_WRONLY, 0666);
	rc = sprintf(buf, "P5 %d %d 255\n", width, height);
	write(fd, buf, rc);		// Write the PPM image header before data
	write(fd, blur_buffer, pgm_size);	// Write out all RGB pixel data
	close(fd);
    }

    for (j = 0; j < height; j++) {
	for (i = 0; i < width; i++) {
	    if (pgm_buffer[j * width + i] <= blur_buffer[j * width + i]) {
		out_buffer[j * width + i] = 0;
	    } else {
		out_buffer[j * width + i] = 255;
	    }
	}
    }

    // fax - b < blur_radius > -o < offset > -s(smoothing) foo.jpg;
    // creates foo.pgm

    // post process with a very slight blur to smooth the lines
    xblur(out_buffer, blur_buffer, width, height,sradius);

    fd = open(outfile, O_CREAT | O_WRONLY, 0666);
    rc = sprintf(buf, "P5 %d %d 255\n", width, height);
    write(fd, buf, rc);		// Write the PPM image header before data
    write(fd, blur_buffer, pgm_size);	// Write out all RGB pixel data
    close(fd);

    free(pgm_buffer);
    free(blur_buffer);
    free(out_buffer);

    if (dogif) {
	sprintf(cmd, "pamtogif %s > %s; /bin/rm %s\n", outfile, giffile, outfile);
	system(cmd);
    }


    return EXIT_SUCCESS;
}

// look up an x,y pixel in the buffer handling edge effects
unsigned char look(unsigned char *buffer, int x, int y, int maxw, int maxh)
{

    // wrap around conditions, mirror at boundaries
    if (x < 0) 		x = -x;
    if (x > (maxw - 1)) x = 2*maxw-2-x;
    if (y < 0) 		y = -y;
    if (y > (maxh - 1)) y = 2*maxh-2-y;

    return (buffer[y * maxw + x]);
}

// fast blur using accumulator method to implement a boxcar
// blur y direction and then x direction independently

void fblur(unsigned char *pgm_buffer, unsigned char *blur_buffer, int width, int height, int radius)
{
    int x, y, v;
    int a, b;
    unsigned int c;
    unsigned char *tmp_buffer;

    tmp_buffer = (unsigned char *) malloc(width*height);

    // blur in y direction 
    for (x = 0; x < width; x++) {
	c=0;	// count accumulator
	for (y = -radius; y < height+radius; y++) {
	    c += look(pgm_buffer, x, y, width, height);
	    if (y>radius) {
		c -= look(pgm_buffer, x, y-2*radius, width, height);
	    }
	    if ( ((y-radius)>=0) && ((y-radius)<height)) {
		tmp_buffer[(y-radius)*width + x] = (c/(2*radius+1));
	    }
	}
    }

    // blur in x direction
    for (y = 0; y < height; y++) {
	c=0;	
	for (x = -radius; x < width+radius; x++) {
	    c += look(tmp_buffer, x, y, width, height);
	    if (x>radius) {
		c -= look(tmp_buffer, x-2*radius, y, width, height);
	    }
	    if ( ((x-radius)>=0) && ((x-radius)<width)) {
		blur_buffer[y*width + (x-radius)] =  (c/(2*radius+1));
	    }
	}
    }


    free(tmp_buffer);
}

void xblur(unsigned char *pgm_buffer, unsigned char *blur_buffer, int width, int height, int radius)
{
    int x, y, v;
    int a, b;
    for (y = 0; y < height; y++) {
	for (x = 0; x < width; x++) {
	    v = 0;
	    for (a = -radius; a <= radius; a++) {
		for (b = -radius; b <= radius; b++) {
		    v += look(pgm_buffer, x + a, y + b, width, height);
		}
	    }
	    blur_buffer[y * width + x] =
		v / (4 * radius * radius + 4 * radius + 1);
	}
    }
}

void blur(unsigned char *pgm_buffer, unsigned char *blur_buffer, int width, int height)
{
    int x, y, v;
    for (y = 0; y < height; y++) {
	for (x = 0; x < width; x++) {
	    v = 1 * look(pgm_buffer, x - 1, y - 1, width, height);
	    v += 2 * look(pgm_buffer, x, y - 1, width, height);
	    v += 1 * look(pgm_buffer, x + 1, y - 1, width, height);
	    v += 2 * look(pgm_buffer, x - 1, y, width, height);
	    v += 4 * look(pgm_buffer, x, y, width, height);
	    v += 2 * look(pgm_buffer, x + 1, y, width, height);
	    v += 1 * look(pgm_buffer, x - 1, y + 1, width, height);
	    v += 2 * look(pgm_buffer, x, y + 1, width, height);
	    v += 1 * look(pgm_buffer, x + 1, y + 1, width, height);
	    blur_buffer[y * width + x] = v / 16;
	}
    }
}
