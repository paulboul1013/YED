#define _DEFAULT_SOURCE
#define _BSD_SOURCE
#define _GNU_SOURCE

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "tui/yed_tui.h"

//defines
#define CTRL_KEY(k) ((k) & 0x1f)

#define YED_VERSION "0.0.1"
#define YED_TAB_STOP 4
#define YED_QUIT_TIMES 2
#define YED_FAST_MOVE_STEP 5 //cells moved by ctrl + arrow keys

enum editor_key {
	BACKSPACE = 127,
	ARROW_LEFT = 1000,
	ARROW_RIGHT,
	ARROW_UP,
	ARROW_DOWN,
	DEL_KEY,
	HOME_KEY,
	END_KEY,
	PAGE_UP,
	PAGE_DOWN,
	MOUSE_SCROLL_UP,
	MOUSE_SCROLL_DOWN,
	CTRL_ARROW_LEFT,
	CTRL_ARROW_RIGHT,
	CTRL_ARROW_UP,
	CTRL_ARROW_DOWN
};

enum editor_hight_light {
	HL_NORMAL = 0,
	HL_COMMENT,
	HL_MLCOMMENT,
	HL_KEYWORD1,
	HL_KEYWORD2,
	HL_STRING,
	HL_NUMBER,
	HL_MATCH
};

#define HL_HIGHLIGHT_NUMBERS (1<<0)
#define HL_HIGHLIGHT_STRINGS (1<<1)

//data
struct editor_syntax {
	char *file_type;
	char **file_match;
	char **keywords;
	char *singleline_comment_start;
	char *multiline_comment_start;
	char *multiline_comment_end;
	int flags;
};

typedef struct erow {
	int idx;
	int size;
	int rsize;
	char *chars;
	char *render;
	unsigned char *hl;
	int hl_open_comment;
} erow;

struct editor_config {
	int cx,cy; //cursor x and y coordinate
	int rx; //render x coordinate
	int rowoff; //cursor row offset
	int coloff; //cursor column offset
	int screen_rows; //screen rows
	int screen_cols; //screen columns
	struct termios orig_termios;
	int numrows;
	erow *row;
	int dirty;
	char *filename;
	char statusmsg[80];
	time_t statusmsg_time;
	struct editor_syntax *syntax;
};

struct editor_config E;

//filetypes
char *C_HL_extension[] = {".c",".h",".cpp",NULL};
char *C_HL_keywords[] = {
	"switch", "if", "while", "for", "break", "continue", "return", "else",
	"struct", "union", "typedef", "static", "enum", "class", "case",
	"int|", "long|", "double|", "float|", "char|", "unsigned|", "signed|",
	"void|", NULL
};

struct editor_syntax HLDB[] ={
	{
		"c",
		C_HL_extension,
		C_HL_keywords,
		"//",
		"/*",
		"*/",
		HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS
	},
};

#define HLDB_ENTRIES (sizeof(HLDB)/sizeof(HLDB[0]))

//prototypes
void editor_set_status_message(const char *fmt, ...);
void editor_refresh_screen();
char *editor_prompt(char *prompt,void (*callback)(char *,int));
//terminal

//use number of the rows to calculate the width of the line number
int editor_line_number_width() {
	int rows = E.numrows;
	int digits = 1;

	while(rows>=10) {
		rows/=10;
		digits++;
	}

	return digits;
}

void die(const char *s) {
	write(STDOUT_FILENO,"\x1b[2J",4);
	write(STDOUT_FILENO,"\x1b[H",3);

	perror(s);
	exit(1);
}

void disable_rawmode() {
	if (tcsetattr(STDIN_FILENO,TCSAFLUSH,&E.orig_termios)==-1) {
		die("tcsetattr");
	}
	write(STDOUT_FILENO, "\x1b[?1000l", 8); //disable basic mouse reporting
	write(STDOUT_FILENO, "\x1b[?1006l", 8); //disable SGR extended mouse mode
	write(STDOUT_FILENO, "\x1b[0m\x1b[?25h", 10); //reset colors and show cursor
	write(STDOUT_FILENO, "\x1b[?1049l", 8); //disable alternate screen buffer
}

void enable_rawmode() {
	//get terminal input
	if (tcgetattr(STDIN_FILENO,&E.orig_termios)==-1){
		die("tcgetattr");
	} 
	atexit(disable_rawmode); //when program exit, disable raw mode

	
	struct termios raw = E.orig_termios;

	raw.c_iflag &= ~(BRKINT | INPCK | ISTRIP | ICRNL | IXON); //turn off ctrl-s and ctrl-q, and translate '\r' to '\n'
	raw.c_oflag &= ~(OPOST); //turn off output processing，'\r\n' to '\n'

	raw.c_cflag |= (CS8);
	//turn off echo characters,turn off canonical mode,turn off ctrl-c and ctrl-z signals
	raw.c_lflag &= ~(ECHO | ICANON | IEXTEN| ISIG); 

	raw.c_cc[VMIN] = 0;
	raw.c_cc[VTIME] = 1;

	write(STDOUT_FILENO, "\x1b[?1000h", 8); //enable basic mouse reporting
	write(STDOUT_FILENO, "\x1b[?1006h", 8); //enable SGR extended mouse mode
	write(STDOUT_FILENO, "\x1b[?1049h", 8); //enable alternate screen buffer

	if (tcsetattr(STDIN_FILENO, TCSAFLUSH,&raw)) {
		die("tcsetattr");
	}
}

int editor_readkey() {
	int nread;
	char c;
	while ((nread = read(STDIN_FILENO,&c,1))!=1) {
		if (nread==-1 && errno != EAGAIN) {
			die("read");
		}
	}

	if (c=='\x1b') { //escape sequence
		char seq[3];

		if (read(STDIN_FILENO,&seq[0],1)!= 1) {
			return '\x1b';
		}
		if (read(STDIN_FILENO,&seq[1],1)!=1) {
			return '\x1b';
		}

		if (seq[0]=='[') {
			if (seq[1]>='0' && seq[1]<='9') {
				if (read(STDIN_FILENO,&seq[2],1)!=1) {
					return '\x1b';
				}

				if (seq[2]=='~') { //parse page up and page down
					switch (seq[1]) {
						case '1' : return HOME_KEY;
						case '3' : return DEL_KEY;
						case '4' : return END_KEY;
						case '5' : return PAGE_UP;
						case '6' : return PAGE_DOWN;
						case '7' : return HOME_KEY;
						case '8' : return END_KEY;
					}
				}
				else if (seq[2]==';') { //modified arrow keys: ESC[1;<modifier><A-D>
					char modifier,final;
					if (read(STDIN_FILENO,&modifier,1)!=1 || read(STDIN_FILENO,&final,1)!=1) {
						return '\x1b';
					}
					int ctrl = (modifier=='5'); //5 = ctrl, other modifiers act as a plain arrow
					switch (final) {
						case 'A' : return ctrl ? CTRL_ARROW_UP : ARROW_UP;
						case 'B' : return ctrl ? CTRL_ARROW_DOWN : ARROW_DOWN;
						case 'C' : return ctrl ? CTRL_ARROW_RIGHT : ARROW_RIGHT;
						case 'D' : return ctrl ? CTRL_ARROW_LEFT : ARROW_LEFT;
					}
				}
			} 
			//parse mouse scroll format
			else if (seq[1]=='<'){ //ESC[<64;10;20M
				char buf[32];
				int i=0;

				while (i<(int)sizeof(buf)-1) {
					if (read(STDIN_FILENO,&buf[i],1)!=1){
						return '\x1b'; //return esc
					}
					if (buf[i]=='M' || buf[i]=='m'){ //end of the mouse sequence
						break;
					}
					i++;
				}
				buf[i+1]='\0';

				int button,x,y;
				char event_type;
				if (sscanf(buf,"%d;%d;%d%c",&button,&x,&y,&event_type)==4) {
					if (button==64) {
						return MOUSE_SCROLL_UP;
					}
					if (button==65) {
						return MOUSE_SCROLL_DOWN;
					}
				}

				return '\x1b';

			} 
			else {
				switch (seq[1]) { //parse arrow keys
					case 'A' :return ARROW_UP;
					case 'B' :return ARROW_DOWN;
					case 'C' :return ARROW_RIGHT;
					case 'D' :return ARROW_LEFT;
					case 'H' : return HOME_KEY;
					case 'F' : return END_KEY;
				}
			}

		} else if (seq[0]=='O') {
			switch (seq[1]) {
				case 'H' : return HOME_KEY;
				case 'F' : return END_KEY;
			}
		}

		return '\x1b';
		
	} else {
		return c;
	}
}

int get_cursor_position(int *rows,int *cols) {
	char buf[32];
	unsigned int i =0;
	
	if (write(STDOUT_FILENO,"\xb[6n",4)!=4) {
		return -1;
	}

	while (i<sizeof(buf)-1) {
		if (read(STDIN_FILENO,&buf[i],1)!=1) {
			break;
		}
		if (buf[i]=='R') {
			break;
		}
		i++;
	}
	buf[i] = '\0';

	//non-escape sequence
	if (buf[0] != '\x1b' || buf[1] !='[') {
		return -1;
	}
	//parse the cursor position from escape sequence
	//format: <esc>[<rows>;<cols>
	if (sscanf(&buf[2],"%d;%d",rows,cols)!=2) {
		return -1;
	}
	
	return 0;
}

int get_window_size(int *rows,int *cols) {
	struct winsize ws;

	if (ioctl(STDOUT_FILENO,TIOCGWINSZ,&ws)==-1 || ws.ws_col == 0) {
		if (write(STDOUT_FILENO,"\x1b[999C\x1b[999B",12)!=12) {
			return -1;
		}
		return get_cursor_position(rows,cols);
	} else {
		*cols = ws.ws_col;
		*rows = ws.ws_row;
		return 0;
	}

	return -1;
}


//syntax highlighting
int is_separator(int c){
	return isspace(c) || c=='\0' || strchr(",.()+-/*=~%<>[];",c)!=NULL;
}

void editor_update_syntax(erow *row) {
	row->hl = realloc(row->hl,row->rsize);
	memset(row->hl,HL_NORMAL,row->rsize);

	if (E.syntax==NULL) {
		return;
	}

	char **keywords = E.syntax->keywords;

	char *scs = E.syntax->singleline_comment_start;
	char *mcs = E.syntax->multiline_comment_start;
	char *mce = E.syntax->multiline_comment_end;

	int scs_len = scs ? strlen(scs) : 0;
	int mcs_len = mcs ? strlen(mcs) : 0;
	int mce_len = mce ? strlen(mce) : 0;


	int prev_sep = 1;
	int in_string = 0;
	int in_comment = (row->idx > 0 && E.row[row->idx-1].hl_open_comment);

	int i=0;
	while (i < row->rsize){
		char c= row->render[i];
		unsigned char prev_hl = (i>0)? row->hl[i-1]:HL_NORMAL;


		if (scs_len && !in_string && !in_comment) { //have single line comment and not in string "..."
			if (!strncmp(&row->render[i],scs,scs_len)) { //copy rest of the  text to hl buffer
				memset(&row->hl[i],HL_COMMENT,row->rsize-i);
				break;
			}
		}

		if (mcs_len && mce_len && !in_string) {
			if (in_comment) {
				row->hl[i]=HL_MLCOMMENT; //comment text 
				if (!strncmp(&row->render[i],mce,mce_len)) { //comment end
					memset(&row->hl[i],HL_MLCOMMENT,mce_len);
					i += mce_len;
					in_comment=0;
					prev_sep=1;
					continue;
				} else{ //comment text
					i++;
					continue;
				}
			} else if (!strncmp(&row->render[i],mcs,mcs_len)) { //comment start
				memset(&row->hl[i],HL_MLCOMMENT,mcs_len);
				i+=mcs_len;
				in_comment=1;
				continue;
			}
		}
		
		if (E.syntax->flags & HL_HIGHLIGHT_STRINGS) {
			if (in_string) { 
				row->hl[i]=HL_STRING;
				if (c=='\\' && i+1 < row->rsize) {  // '\' in the string
					row->hl[i+1]=HL_STRING;
					i+=2;
					continue;
				}

				if (c==in_string) { //encounter the closing quote
					in_string=0;
				} 
				i++;
				prev_sep=1;
				continue;
			}else{
				if (c=='"' || c=='\'') { //first encounter the begin quote
					in_string=c;
					row->hl[i]=HL_STRING;
					i++;
					continue;
				}
			}
		}

		if (E.syntax->flags & HL_HIGHLIGHT_NUMBERS) {
			if ((isdigit(c) && (prev_sep || prev_hl==HL_NUMBER)) ||
				(c=='.' && prev_hl==HL_NUMBER)){
				//continous number and decimal point
				row->hl[i] = HL_NUMBER;
				i++;
				prev_sep=0;
				continue;
			}
		}


		if (prev_sep) { //check if the current character is a keyword
			int j;
			for(j=0;keywords[j];j++) {
				int klen=strlen(keywords[j]);
				int kw2=keywords[j][klen-1]=='|'; //check if the keyword is a second type of keyword
				if (kw2) {
					klen--;
				}

				if (!strncmp(&row->render[i],keywords[j],klen) &&
					is_separator(row->render[i+klen])) {
						memset(&row->hl[i],kw2 ? HL_KEYWORD2 : HL_KEYWORD1,klen);
						i+=klen;
						break;
				}
			}

			if (keywords[j]!=NULL) {
				prev_sep =0;
				continue;
			}
		}

		prev_sep = is_separator(c);
		i++;
	}

	int changed = (row->hl_open_comment!=in_comment);
	row->hl_open_comment = in_comment;
	if (changed && row->idx+1 < E.numrows) {
		editor_update_syntax(&E.row[row->idx+1]);
	}
}

void editor_select_syntax_highlight() {
	E.syntax = NULL;

	if (E.filename==NULL) {
		return;
	}

	char *ext=strchr(E.filename,'.');

	for(unsigned int j=0;j<HLDB_ENTRIES;j++) {
		struct editor_syntax *s=&HLDB[j];
		unsigned int i=0;
		while (s->file_match[i]) {
			int is_ext=(s->file_match[i][0]=='.');
			if ((is_ext && ext && !strcmp(ext,s->file_match[i])) ||
				(!is_ext && strstr(E.filename,s->file_match[i]))) {
					E.syntax=s;

					int filerow;
					for (filerow=0;filerow<E.numrows;filerow++){
						editor_update_syntax(&E.row[filerow]);
					}

					return;
				}
			i++;
		}
	}
}

//maps values in hl to the styles of yed_tui.h
int editor_syntax_to_style(int hl) {
	switch (hl) {
		case HL_COMMENT:
		case HL_MLCOMMENT:
			return YED_STYLE_COMMENT;
		case HL_KEYWORD1:
			return YED_STYLE_KEYWORD1;
		case HL_KEYWORD2:
			return YED_STYLE_KEYWORD2;
		case HL_STRING:
			return YED_STYLE_STRING;
		case HL_NUMBER:
			return YED_STYLE_NUMBER;
		case HL_MATCH:
			return YED_STYLE_MATCH;
		default:
			return YED_STYLE_TEXT;
	}
}


//row operations
int editor_row_cx_to_rx(erow *row,int cx) {
	int rx=0;
	int j;
	for(j=0;j<cx;j++) {
		if (row->chars[j]=='\t') {
			//The rx++ below counts the tab's final column.
			rx+=(YED_TAB_STOP-1)-(rx%YED_TAB_STOP);
		}
		rx++;
	}
	return rx;
}

int editor_row_rx_to_cx(erow *row,int rx) {
	int cur_rx = 0;
	int cx;
	for (cx=0;cx<row->size;cx++){
		if (row->chars[cx]=='\t') {
			cur_rx += (YED_TAB_STOP-1)-(cur_rx%YED_TAB_STOP);
		}
		cur_rx++;

		if (cur_rx > rx) {
			return cx;
		}
	}

	return cx;
}

void editor_update_row(erow *row) {
	int tabs=0;
	int j;
	for(j=0;j<row->size;j++) {
		if (row->chars[j]=='\t') { //count the number of tabs
			tabs++;
		}
	}

	free(row->render);
	row->render = malloc(row->size+tabs*(YED_TAB_STOP-1)+1);
	
	int idx=0;
	for(j=0;j<row->size;j++){
		if (row->chars[j]=='\t') { //replace tab with spaces
			row->render[idx++] = ' ';
			while(idx%YED_TAB_STOP!=0) row->render[idx++] =' '; //render rest of tabs 
		} else{
			row->render[idx++] = row->chars[j];
		}
		
	}

	row->render[idx] = '\0';
	row->rsize = idx;

	editor_update_syntax(row);
}

void editor_insert_row(int at,char *s,size_t len) {
	if (at < 0 || at > E.numrows) {
		return;
	}

	E.row = realloc(E.row,sizeof(erow)*(E.numrows+1));
	memmove(&E.row[at+1],&E.row[at],sizeof(erow)*(E.numrows-at));
	for (int j=at+1;j<=E.numrows;j++) { //make sure update idx of each row is inserted
		E.row[j].idx++;
	}

	E.row[at].idx = at;
	
	E.row[at].size = len;
	E.row[at].chars = malloc(len+1);
	memcpy(E.row[at].chars,s,len);
	E.row[at].chars[len]='\0';

	E.row[at].rsize = 0;
	E.row[at].render = NULL;
	E.row[at].hl = NULL;
	E.row[at].hl_open_comment = 0;
	editor_update_row(&E.row[at]);

	E.numrows++;
	E.dirty++;
}

void editor_free_row(erow *row) {
	free(row->render);
	free(row->chars);
	free(row->hl);
}

void editor_del_row(int at){
	if (at < 0 || at >= E.numrows) {
		return;
	}

	editor_free_row(&E.row[at]);
	memmove(&E.row[at],&E.row[at+1],sizeof(erow)*(E.numrows-at-1));
	for (int j=at;j<E.numrows;j++) { //make sure update idx of each row after deletion
		E.row[j].idx--;
	}
	E.numrows--;
	E.dirty++;
}

void editor_row_insert_char(erow *row,int at,int c) {
	if (at < 0 || at > row->size) {
		at= row->size;
	}
	row->chars = realloc(row->chars,row->size+2);
	memmove(&row->chars[at+1],&row->chars[at],row->size-at+1);
	row->size++;
	row->chars[at]=c;
	editor_update_row(row);
	E.dirty++;
}

void editor_row_append_string(erow *row,char *s,size_t len) {
	row->chars = realloc(row->chars,row->size+len+1);
	memcpy(&row->chars[row->size],s,len);
	row->size+=len;
	row->chars[row->size] = '\0';
	editor_update_row(row);
	E.dirty++;
}

void editor_row_del_char(erow *row,int at) {
	if (at < 0 || at >= row->size) {
		return;
	}

	memmove(&row->chars[at],&row->chars[at+1],row->size-at);
	row->size--;
	editor_update_row(row);
	E.dirty++;
}


// editor operations
void editor_insert_char(int c) {
	if (E.cy==E.numrows) { //cursor on the tilde line insert new line
		editor_insert_row(E.numrows,"",0);
	}
	editor_row_insert_char(&E.row[E.cy],E.cx,c);
	E.cx++;
}

void editor_insert_newline() {
	if (E.cx==0){
		editor_insert_row(E.cy,"",0);
	} else {
		erow *row = &E.row[E.cy];
		editor_insert_row(E.cy+1,&row->chars[E.cx],row->size-E.cx);
		row = &E.row[E.cy];
		row->size=E.cx;
		row->chars[row->size] = '\0';
		editor_update_row(row);
	}
	E.cy++;
	E.cx=0;
}

void editor_del_char() {
	if (E.cy == E.numrows) {
		return;
	}

	if (E.cx==0 && E.cy==0) {
		return;
	}

	erow *row = &E.row[E.cy];
	if (E.cx>0){
		editor_row_del_char(row,E.cx-1);
		E.cx--;
	} else{ 
		//cursor in the start of the line
		// and then delete character and copy the previous line to the current line
		E.cx = E.row[E.cy-1].size;
		editor_row_append_string(&E.row[E.cy-1],row->chars,row->size);
		editor_del_row(E.cy);
		E.cy--;
	}
}

static int is_word_char(int c) {
	return isalnum(c) || c=='_';
}

//delete the word before the cursor (ctrl + backspace):
//spaces first, then a run of word characters or a run of punctuation
void editor_del_word() {
	if (E.cy == E.numrows || E.cx == 0) { //nothing to the left: behave like backspace
		editor_del_char();
		return;
	}

	while (E.cx > 0 && isspace((unsigned char)E.row[E.cy].chars[E.cx-1])) {
		editor_del_char();
	}
	if (E.cx == 0) {
		return;
	}

	int word = is_word_char((unsigned char)E.row[E.cy].chars[E.cx-1]);
	while (E.cx > 0) {
		unsigned char c = E.row[E.cy].chars[E.cx-1];
		if (isspace(c) || is_word_char(c) != word) {
			break;
		}
		editor_del_char();
	}
}

//file i/o
char *editor_rows_to_string(int *buflen) {
	int totlen=0;
	int j;
	for(j=0;j<E.numrows;j++){ //total file text length
		totlen += E.row[j].size+1;
	}
	*buflen = totlen;

	char *buf = malloc(totlen);//allocate buffer for all file text
	char *p= buf;
	for(j=0;j<E.numrows;j++) { //copy all text to buffer
		memcpy(p,E.row[j].chars,E.row[j].size);
		p+=E.row[j].size;
		*p='\n'; //add last character '\n'
		p++; //next line
	}

	return buf;
}

void editor_open(char *filename) {
	free(E.filename);
	E.filename = strdup(filename);

	editor_select_syntax_highlight();

	FILE *fp = fopen(filename,"r");
	if (!fp) {
		die("fopen");
	}

	char *line=NULL;
	size_t linecap = 0;
	ssize_t linelen;

	while ((linelen = getline(&line,&linecap,fp))!=-1) {
		while (linelen > 0 &&  (line[linelen-1]=='\n' ||
		line[linelen-1]=='\r')){ //strip off the '\r' or '\n' at the end of the line
			linelen--;
		}
		editor_insert_row(E.numrows,line,linelen);
	}

	free(line);
	fclose(fp);
	E.dirty = 0;
}

void editor_save() {
	if (E.filename==NULL) { //open new file
		E.filename = editor_prompt("save as : %s (ESC to cancel)",NULL);
		if (E.filename==NULL) {
			editor_set_status_message("save aborted");
			return;
		}
		editor_select_syntax_highlight();//when save as specific file,select the syntax highlight style
	}

	int len;
	char *buf = editor_rows_to_string(&len);

	int fd = open(E.filename,O_RDWR|O_CREAT,0644);
	if (fd!=-1){
		if (ftruncate(fd,len)!=-1){ //sets the file size to the specified length
			if (write(fd,buf,len)==len){ //write the file content to the file
				close(fd);
				free(buf);
				E.dirty = 0;
				editor_set_status_message("%d bytes written to disk",len);
				return;
			}
		}
		close(fd);
	}

	free(buf);
	editor_set_status_message("can't save I/O error: %s",strerror(errno));
}


//find 
void editor_find_callback(char *query, int key) {
	static int last_match = -1;
	static int direction = 1;

	static int saved_hl_line;
	static char *saved_hl=NULL;

	if (saved_hl) {
		memcpy(E.row[saved_hl_line].hl,saved_hl,E.row[saved_hl_line].rsize);
		free(saved_hl);
		saved_hl=NULL;
	}

	if (key=='\r' || key=='\x1b') {
		last_match = -1;
		direction = 1;
		return;
	} else if (key==ARROW_RIGHT || key==ARROW_DOWN) {
		direction=1;
	} else if (key==ARROW_LEFT || key==ARROW_UP) {
		direction = -1;
	} else{
		last_match = -1;
		direction = 1;
	}

	if (last_match==-1) {
		direction = 1;
	}
	int current = last_match;

	int i;
	for (i=0;i<E.numrows;i++){
		current += direction;
		if (current==-1) {
			current = E.numrows-1;
		} else if (current==E.numrows) {
			current = 0;
		}
		erow * row=&E.row[current];
		char *match=strstr(row->render,query);
		if (match) {
			last_match = current;
			E.cy=current;
			E.cx = editor_row_rx_to_cx(row,match-row->render);
			E.rowoff = E.numrows;
			
			saved_hl_line = current;
			saved_hl = malloc(row->rsize);
			memcpy(saved_hl,row->hl,row->rsize);

			memset(&row->hl[match-row->render],HL_MATCH,strlen(query));
			break;
		}
	}
}

void editor_find() {
	int saved_cx = E.cx;
	int saved_cy = E.cy;
	int saved_rowoff = E.rowoff;
	int saved_coloff= E.coloff;

	char *query = editor_prompt("Search: %s (ESC to cancel, Arrow keys find next, Enter to quit)",editor_find_callback);

	if (query) {
		free(query);
	} else {
		E.cx = saved_cx;
		E.cy = saved_cy;
		E.coloff = saved_coloff;
		E.rowoff = saved_rowoff;
	}

}

// append buffer
struct abuf {
	char *b;
	int len;
};

#define ABUF_INIT {NULL,0}

void ab_append(struct abuf *ab, const char *s,int len) {
	char *new = realloc(ab->b,ab->len+len);

	if (new==NULL) {
		return;
	}

	memcpy(&new[ab->len],s,len);
	ab->b = new;
	ab->len += len;
}

void ab_free(struct abuf *ab) {
	free(ab->b);
}

//output
void editor_scroll() {
	E.rx = 0;
	if (E.cy < E.numrows) {
		E.rx = editor_row_cx_to_rx(&E.row[E.cy],E.cx);
	}

	if (E.cy < E.rowoff) { // in the visible region setting offset with current cursor position
		E.rowoff = E.cy;
	}
	if (E.cy >= E.rowoff + E.screen_rows) { //out of bottom screen
		E.rowoff = E.cy - E.screen_rows +1;
	}
	if (E.rx < E.coloff) { //in the visible region
		E.coloff = E.rx;
	}
	int text_width = E.screen_cols - editor_line_number_width() - 3;
	if (text_width < 1) text_width = 1;
	if (E.rx >= E.coloff+text_width) { //out of right text area
		E.coloff = E.rx - text_width + 1;
	}
}

//length of the UTF-8 sequence that starts with byte c (1 for anything else)
int utf8_sequence_length(unsigned char c) {
	if (c >= 0xf0 && c < 0xf8) return 4;
	if (c >= 0xe0) return c < 0xf0 ? 3 : 1;
	if (c >= 0xc0) return 2;
	return 1;
}

//draws the visible part of one file row from screen column x on row y.
//every byte takes one column, as the cursor counts them: a multi-byte
//UTF-8 character is drawn at its first byte and its other bytes stay blank.
void editor_draw_row_text(erow *row, int x, int y, int text_width) {
	int len = row->rsize - E.coloff;
	if (len < 0) len = 0;
	if (len > text_width) len = text_width;
	char *c = &row->render[E.coloff];
	unsigned char *hl = &row->hl[E.coloff];
	int j = 0;

	while (j < len) {
		unsigned char ch = (unsigned char)c[j];
		int style = editor_syntax_to_style(hl[j]);
		if (ch >= 0x80 && ch < 0xc0) { //continuation byte of a character cut by the left edge
			j++;
			continue;
		}
		if (iscntrl(ch)) {
			yed_tui_put(x + j, y, (ch <= 26) ? '@' + ch : '?', YED_STYLE_CONTROL);
			j++;
			continue;
		}
		int seq = utf8_sequence_length(ch);
		if (seq > 1 && j + seq <= row->rsize - E.coloff) {
			yed_tui_text(x + j, y, &c[j], seq, style);
			j += seq;
		} else {
			yed_tui_put(x + j, y, ch < 0x80 ? ch : '?', style);
			j++;
		}
	}
}

void editor_draw_rows(void) {
	int y;

	//number + space + "│" + space
	//E.numrows =0 -> row line width = 1
	//E.numrows =100 -> row line width = 3
	int line_width = editor_line_number_width();
	int gutter_width = line_width+3;
	int text_width = E.screen_cols - gutter_width;
	if (text_width < 0) {
		text_width = 0;
	}

	for(y=0;y<E.screen_rows;y++){
		int filerow = y+E.rowoff;
		char lineno[32];

		if (filerow>=E.numrows) {
			yed_tui_put(gutter_width, y, '~', YED_STYLE_EMPTY);
		} else { //render text of file
			int current = filerow == E.cy;
			if (current) {
				yed_tui_fill(0, y, E.screen_cols, YED_STYLE_CURRENT_LINE);
			}
			int len = snprintf(lineno, sizeof(lineno), "%*d", line_width, filerow + 1);
			yed_tui_text(0, y, lineno, len, current ? YED_STYLE_GUTTER_CURRENT : YED_STYLE_GUTTER);
			editor_draw_row_text(&E.row[filerow], gutter_width, y, text_width);
		}
		yed_tui_put(line_width + 1, y, 0x2502, YED_STYLE_GUTTER_RULE); //│
	}

	//the gutter rule is the scroll bar's track
	yed_tui_scroll_thumb(line_width + 1, 0, E.screen_rows, E.numrows, E.rowoff);

	if (E.numrows == 0) {
		yed_tui_welcome(gutter_width, 0, text_width, E.screen_rows, YED_VERSION);
	}
}

void editor_draw_statusbar(void) {
	char rstatus[80];
	snprintf(rstatus,sizeof(rstatus),"%s  Ln %d/%d  Col %d",
	E.syntax? E.syntax->file_type: "plain text",E.cy+1,E.numrows,E.rx+1);
	yed_tui_status_bar(E.screen_rows, E.filename ? E.filename : "[No Name]", E.dirty, rstatus);
}

void editor_draw_messagebar(void) {
	int visible = E.statusmsg[0] && time(NULL)-E.statusmsg_time < 5; //only show less 5 seconds
	yed_tui_message_bar(E.screen_rows + 1, visible ? E.statusmsg : "");
}

void editor_refresh_screen() {
	editor_scroll();

	yed_tui_begin(E.screen_cols, E.screen_rows + 2);
	editor_draw_rows();
	editor_draw_statusbar();
	editor_draw_messagebar();

	size_t frame_len;
	char *frame = yed_tui_render(&frame_len);

	struct abuf ab = ABUF_INIT;
	ab_append(&ab,"\x1b[?25l",6); //hide cursor
	ab_append(&ab,frame,frame_len); //only the cells that changed

	int gutter_width = editor_line_number_width() + 3;

	char buf[32];
	snprintf(buf,sizeof(buf),"\x1b[%d;%dH",(E.cy-E.rowoff+1),(E.rx-E.coloff+gutter_width+1));
	ab_append(&ab,buf,strlen(buf));

	ab_append(&ab,"\x1b[?25h",6); //show cursor

	write(STDOUT_FILENO,ab.b, ab.len);
	ab_free(&ab);
}

void editor_set_status_message(const char *fmt, ...){
	va_list ap;
	va_start(ap,fmt);
	vsnprintf(E.statusmsg,sizeof(E.statusmsg),fmt,ap);
	va_end(ap);
	E.statusmsg_time = time(NULL); //get current time;
}


//input
char *editor_prompt(char *prompt,void (*callback)(char *,int)) {
	size_t buf_size = 128;
	char *buf = malloc(buf_size);

	size_t buf_len=0;
	buf[0] = '\0';

	while (1) {
		editor_set_status_message(prompt,buf);
		editor_refresh_screen();

		int c = editor_readkey();
		if (c==DEL_KEY || c== CTRL_KEY('h') || c==BACKSPACE) {
			if (buf_len!=0) {
				buf[--buf_len]='\0';
			}
		} else if (c=='\x1b') { //cancel input with press ESC
			editor_set_status_message("");
			if (callback) {
				callback(buf,c);
			}
			free(buf);
			return NULL;
		} else if (c=='\r') { //press enter
			if (buf_len!=0) {
				editor_set_status_message("");
				if (callback) {
					callback(buf,c);
				}
				return buf;
			}
		} else if (!iscntrl(c) && c < 128) { //input normal character
			if (buf_len==buf_size-1){
				buf_size*=2;
				buf = realloc(buf,buf_size);
			}
			buf[buf_len++]=c;
			buf[buf_len] = '\0';
		}

		if (callback) {
			callback(buf,c);
		}
	}
}

void editor_move_cursor(int key) {
	//check cursor is on actual line
	erow *row = (E.cy >= E.numrows) ? NULL: &E.row[E.cy];
	
	switch (key) {
		case ARROW_LEFT:
		if (E.cx!=0) {
			E.cx--;
		}
		else if (E.cy > 0 ) { //move cursor to last line
			E.cy--; //last row
			E.cx = E.row[E.cy].size; //last line last char
		}
		break;

		case ARROW_RIGHT:
		if (row && E.cx < row->size){ //check cursor is on the actual line can move right
			E.cx++;
		}
		else if (row && E.cx==row->size){//move cursor to next line start position
			E.cy++; //next line
			E.cx = 0; //next line start position
		}
		break;
		
		case ARROW_UP:
		if (E.cy!=0) {
			E.cy--;
		}
			break;
		case ARROW_DOWN:
		if (E.cy < E.numrows) {
			E.cy++;
		}
			break;
	}

	row = (E.cy >= E.numrows) ? NULL : &E.row[E.cy];
	int rowlen = row ? row->size : 0;
	if (E.cx > rowlen){
		E.cx = rowlen;
	}
}

void editor_process_keypress() {
	static int quit_times = YED_QUIT_TIMES;
	
	int c = editor_readkey();

	switch (c) {
		case '\r':
			editor_insert_newline();
			break;
		case CTRL_KEY('q'): //mapping ctrl-q to exit
			if (E.dirty && quit_times > 0) {
				editor_set_status_message("WARNING! file is on the unsaved status. press ctrl-q %d more times to quit YED",quit_times);
				quit_times--;
				return;
			}
			write(STDOUT_FILENO,"\x1b[2J",4);
			write(STDOUT_FILENO,"\x1b[H",3);
			exit(0);
			break;

		//mapping mouse scroll up and down to ARROW_UP and ARROW_DOWN
		case MOUSE_SCROLL_UP:{
			int times = 3;
			while (times--) {
				editor_move_cursor(ARROW_UP);
			}
			break;
		}

		case MOUSE_SCROLL_DOWN:{
			int times = 3;
			while (times--) {
				editor_move_cursor(ARROW_DOWN);
			}
			break;
		}

		case CTRL_KEY('s'):
			editor_save();
			break;

		case HOME_KEY:
			E.cx = 0;
			break;
		case END_KEY:
			if (E.cy < E.numrows) { //move cursor to end of the line
				E.cx = E.row[E.cy].size;
			}
			break;

		case CTRL_KEY('f'):
			editor_find();
			break;

		case CTRL_KEY('h'): //most terminals send ctrl + backspace as ^H
		case CTRL_KEY('w'): //vs code's terminal sends it as ^W
			editor_del_word();
			break;

		case BACKSPACE:
		case DEL_KEY:
			if (c==DEL_KEY) { //delete right of the cursor character
				editor_move_cursor(ARROW_RIGHT);
			}
			editor_del_char();
			break;

		case PAGE_UP:
		case PAGE_DOWN:
		{
			if (c==PAGE_UP){ //move cursor to top of screen
				E.cy = E.rowoff; 
			} else if (c==PAGE_DOWN) { //move cursor to bottom of screen
				E.cy = E.rowoff+E.screen_rows-1; 
				if (E.cy > E.numrows) {
					E.cy = E.numrows;
				}
			}
			int times=E.screen_rows;
			while (times--) {
				editor_move_cursor(c==PAGE_UP? ARROW_UP:ARROW_DOWN);
			}
			break;
		}

		case ARROW_UP:
		case ARROW_DOWN:
		case ARROW_LEFT:
		case ARROW_RIGHT:
			editor_move_cursor(c);
			break;

		case CTRL_ARROW_UP:
		case CTRL_ARROW_DOWN:
		case CTRL_ARROW_LEFT:
		case CTRL_ARROW_RIGHT:{
			int key = ARROW_LEFT + (c - CTRL_ARROW_LEFT); //same order as the plain arrows
			int times = YED_FAST_MOVE_STEP;
			while (times--) {
				editor_move_cursor(key);
			}
			break;
		}

		case CTRL_KEY('l'):
		case '\x1b': //[ character
		break;

		default:
			editor_insert_char(c);
			break;
	}

	quit_times = YED_QUIT_TIMES;
}

//init
void init_editor() {

	E.cx = 0;
	E.cy = 0;
	E.rx = 0;
	E.numrows = 0;
	E.row = NULL;
	E.rowoff = 0;
	E.coloff = 0;
	E.filename = NULL;
	E.statusmsg[0]='\0';
	E.statusmsg_time = 0;
	E.dirty = 0;
	E.syntax = NULL;

	if (get_window_size(&E.screen_rows,&E.screen_cols)==-1) {
		die("get_window_size");
	}

	E.screen_rows -=2; //leave space for status bar
}

int main(int argc,char *argv[]) {

	enable_rawmode();
	init_editor();
	if (argc>=2) {
		editor_open(argv[1]);
	}

	

	while (1) {
		editor_refresh_screen();
		editor_process_keypress();
	}

    
    return 0;
}
