// (copy of APIFrontendFiles/ext/rego600/lcd_sim.js, kept on window so both extensions can be loaded together)
// CharLCDSim: an HD44780 style character LCD drawn on a canvas, from the author's 80c552-sim project
// (rego600_reverseEngineer/80c552-sim/components/lcd_sim/lcd_sim.js). Changes for the DALHAL extension: the canvas is
// made with plain DOM (no dom_helpers), no hex() helper, readDDRAM uses this.columns, the dev dump functions
// (print_cgrom_as_binary ...) are left out. The character ROM is lcd_sim_chargen.js (lcd_sim_chargen).
window.CharLCDSim = window.CharLCDSim || class CharLCDSim {
    constructor({container, cgrom, cgram = {}, rows=2, columns=16, charWidth=5, charHeight=8, pixelSize = 1, width=240, height=72, pixelOnColor="#FFF", pixelOffAlpha=0x0A, imageRendering='pixelated'}) {
        if (container == undefined) {
            throw Error("CharLCDSim container cannot be undefined");
        }
        if (cgrom == undefined) {
            throw Error("CharLCDSim cgrom cannot be undefined");
        }
        this.pixelSize = Math.round(pixelSize);
        this.cgrom = cgrom;
        this.cgram = cgram;
        this.ddram = new Uint8Array(rows * columns); // Display Data RAM
        this.charWidth = charWidth;
        this.charHeight = charHeight;
        this.rows = rows;
        this.columns = columns;
        // note this is not a persistent setting as it's only used temporarily  
        this.debugPrintRenderChar = false;
        this.char_Xdistance = (charWidth+1) * this.pixelSize;
        this.char_Ydistance = (charHeight+1) * this.pixelSize;
        this.setPixelOffAlpha(pixelOffAlpha);
        this.pixelOnColor = pixelOnColor;

        
        this.lcd_el_width = columns*this.char_Xdistance;
        this.lce_el_height = rows*this.char_Ydistance;
        this.lcd_el = document.createElement('canvas');
        this.lcd_el.className = "lcd";
        this.lcd_el.style.width = width + 'px';
        this.lcd_el.style.height = height + 'px';
        container.appendChild(this.lcd_el);

        this.lcd_el.width = this.lcd_el_width;
        this.lcd_el.height = this.lce_el_height;
        if (imageRendering) {
            this.lcd_el.style.imageRendering = imageRendering;
        }
        this.clearScreen();
    }

    clearScreen() {
        for (let row = 0; row < this.rows; row++) {
            for (let col = 0; col < this.columns; col++) {
                this.renderChar(' ', row, col);
            }
        }
    }

    writeString(string, row, col) {
        let index = 0;
        for (; (row < this.rows) && (index < string.length); row++) {
            for (; (col < this.columns) && (index < string.length); col++) {
                this.renderChar(string.charCodeAt(index++), row, col);
            }
            col = 0;
        }
    }

    setCGRAM(data) {
        this.cgram = data;
    }

    readDDRAM(row, col) {
        return this.ddram[row * this.columns + col];
    }

    setPixelOffAlpha(alpha) {
        this.pixelOffAlpha = "#ffffff" + alpha.toString(16).padStart(2,'0');
        //console.log(this.pixelOffAlpha);
    }

    setBacklight(on) {
        this.lcd_el.classList.toggle("backlight-on", on);
    }
    /** row and col is zero based, and row=0, col=0 is the first position on top-left */
    renderChar(char, row, col) {
        const index = row * this.columns + col;

        if (this.ddram[index] === char) {
            return;
        }
        this.ddram[index] = char;

        if (this.debugPrintRenderChar === true && row == 2) {
            console.log(`renderChar(0x${char.toString(16)}, row:${row}, col:${col})`);
        }
        
        this.ctx = this.lcd_el.getContext("2d");
        this.ctx.imageSmoothingEnabled = false;

        let glyph = this.cgram[char] || this.cgrom[char];
        if (glyph == undefined) {
            if (char != 0x00) {
                console.log("glyph == undefined @ 0x" + char.toString(16));
            }
            glyph = [];
        }
        const x = col * this.char_Xdistance;
        const y = row * this.char_Ydistance;

        for (let byi = 0; byi < this.charHeight; byi++) {
            let charDataRow = glyph[byi];
            if (typeof charDataRow != "string") {
                this.renderRawValue(charDataRow, x, y, byi);
            } else {
                //console.log("is string: " + charDataRow);
                this.renderStringValue(charDataRow, x, y, byi)
            }
        }
    }
    renderRawValue(bits, x, y, byi) {
        if (bits == undefined) bits = 0x00; // allways render empty if charrom character dont use the extra data
        for (let bii = 0; bii < this.charWidth; bii++) {
            const active = (bits & (1 << (this.charWidth-1 - bii)));
            this.renderOnePixel(x, y, bii, byi, active);
        }
    }
    renderStringValue(charDataRow, x, y, byi) {
        if (charDataRow == undefined) charDataRow = "        "; // allways render empty if charrom character dont use the extra data
        for (let bii = 0; bii < this.charWidth; bii++) {
            let active = charDataRow[bii];
            active = (active != undefined && active != ' ');
            this.renderOnePixel(x, y, bii, byi, active);
        }
    }
    renderOnePixel(x, y, bii, byi, state) {
        if (state) {
            this.ctx.fillStyle = this.pixelOnColor;
            this.ctx.fillRect(
                x + bii * this.pixelSize,
                y + byi * this.pixelSize,
                this.pixelSize,
                this.pixelSize
            );
        } else {
            this.ctx.clearRect(
                x + bii * this.pixelSize,
                y + byi * this.pixelSize,
                this.pixelSize,
                this.pixelSize
            );
            this.ctx.fillStyle = this.pixelOffAlpha;
            this.ctx.fillRect(
                x + bii * this.pixelSize,
                y + byi * this.pixelSize,
                this.pixelSize,
                this.pixelSize
            );
        }
    }
};
