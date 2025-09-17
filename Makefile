
fax: fax.c
	cc -ggdb fax.c -ljpeg -o fax

install: 
	sudo cp fax /usr/local/bin/fax
