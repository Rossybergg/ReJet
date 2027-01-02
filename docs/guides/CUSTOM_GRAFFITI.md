# Add your own graffiti

Turn any picture into graffiti you can spray around Tokyo-to. ReJet does the fiddly part: you don't need to draw anything in the game's editor first.

![The Custom graffiti page, with a picture ready to save as a new design](../images/custom-graffiti.png)

## Step by step

1. Open the ReJet menu (**F1**, or **Back / View** on a controller) and choose **Game > Custom graffiti**.
2. Choose **Open the folder** and copy your pictures into it.
3. Back in ReJet, press **LB / RB** to choose a size, from SS to XL. Changing size also makes ReJet look in the folder again.
4. Leave **Design** on **New design** and choose your file under **Picture**. The preview shows how it will look.
5. Set **Shape**:
   - **Whole picture** fits all of it, with see-through edges if the shape is different.
   - **Fill the design** covers the whole design and trims what doesn't fit.
6. Choose **Save**. It's now one of the game's own designs.

## Spray it in the game

1. In the Garage, open **Graffiti > Pick**. Anywhere else, press **Start** and choose **Graffiti** (with **Game > Menus** set to ReJet).
2. Choose the size, then find your design among **your own graffiti**.
3. Pick it, head out and spray a tag of that size.

![A ReJet design sprayed on a billboard in Shibuya Terminal](../images/graffiti-street.png)

## Making pictures that look good

| Size | Pixels | Shape |
|---|---|---|
| SS, S | 128 x 128 | Square |
| M | 384 x 256 | 3:2 |
| L | 512 x 256 | 2:1 |
| XL | 1024 x 256 | 4:1 |

- Match the shape in the table and nothing gets trimmed. Bigger pictures are fine: ReJet shrinks them.
- Use a **PNG with a see-through background** for tags and lettering. Those parts stay see-through on walls.
- Bold shapes and thick outlines read best. Fine detail is lost at these sizes.
- PNG, JPEG and BMP files work, up to 8192 pixels on a side and just under 64 MB.
- Keep file names under about 60 characters. The page lists up to 64 pictures.

## Good to know

- ReJet never changes designs you drew yourself. **Delete** removes the chosen design from the game for good, so it asks you to press it twice.
- The game has room for 280 designs.
- PAL and NTSC-U discs keep separate designs. Save your picture once on each if you play both.
- If you save over a design in the game's editor, choose it again under **Graffiti > Pick**. The original Xbox game needs this too.
- A design saved with ReJet 0.9.0 or earlier can show as a plain box on walls. Open it in the game's graffiti editor, save it again, then choose it again.

## Where the pictures live

`%LOCALAPPDATA%\rejet\graffiti`, or `data\graffiti` beside `ReJet.exe` in a [portable setup](SAVES_AND_PORTABLE.md#portable-setup).
