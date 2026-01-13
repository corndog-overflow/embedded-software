FILE2 = qsort_large.c
all: qsort_large

qsort_large: qsort_large.c Makefile
	gcc qsort_large.c -o qsort_large -lm -g -pg -O3

clean:
	rm -rf qsort_large output* gmon.out