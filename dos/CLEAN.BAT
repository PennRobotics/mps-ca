@echo off
rem Deletes what MAKEFILE builds: objects, programs, maps
if exist *.OBJ del *.OBJ
if exist *.MAP del *.MAP
if exist COVERT.EXE del COVERT.EXE
if exist INTRO.EXE del INTRO.EXE
if exist FINAL.EXE del FINAL.EXE
if exist GAME.EXE del GAME.EXE
if exist TAC.EXE del TAC.EXE
if exist CHASE.EXE del CHASE.EXE
if exist CODE.EXE del CODE.EXE
if exist BUG.EXE del BUG.EXE
