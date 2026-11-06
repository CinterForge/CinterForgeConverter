#ifndef CONTOURS_H
#define CONTOURS_H

/***************************************************************************
 *   Copyright (C) 2007 by Bjorn Harpe,,,   *
 *   bjorn@ouelong.com   *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 *   This program is distributed in the cinter that it will be useful,       *
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of        *
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         *
 *   GNU General Public License for more details.                          *
 *                                                                         *
 *   You should have received a copy of the GNU General Public License     *
 *   along with this program; if not, write to the                         *
 *   Free Software Foundation, Inc.,                                       *
 *   59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.             *
 ***************************************************************************/

// based on the work of Paul Bourke and Nicholas Yue
#include <stdio.h>
#include <math.h>
/***************************************************************************
 *   Copyright (C) 2007 by Bjorn Harpe,,,   *
 *   bjorn@Ouelong.com   *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 *   This program is distributed in the cinter that it will be useful,       *
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of        *
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         *
 *   GNU General Public License for more details.                          *
 *                                                                         *
 *   You should have received a copy of the GNU General Public License     *
 *   along with this program; if not, write to the                         *
 *   Free Software Foundation, Inc.,                                       *
 *   59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.             *
 ***************************************************************************/

#include <vector>
#include <algorithm>

#include "CraftMaster/Core/CraftMasterTypes.h"

struct SVector
{
   double dx, dy;
};

struct SPoint
{
   SPoint(double x_i, double y_i)
   {
      this->x = x_i;
      this->y = y_i;
   }
   SPoint() {}
   double x, y;
};

struct SPair
{
   SPair(SPoint p1_i, SPoint p2_i)
   {
      this->p1 = p1_i;
      this->p2 = p2_i;
   }
   SPair reverse() { return (SPair(p2, p1)); }
   SPoint p1, p2;
};

class CContour
{
public:
   CContour() { contour = NULL; }
   ~CContour();
   int merge(CContour *c);
   int reverse();
   int add_vector(SPoint start, SPoint end);
   int condense(double difference = 0.000000001);
   int dump(MCImageBuffer &imageBuffer, int l);
   bool closed();
   SPoint start() { return (_start); }
   SPoint end() { return (_end); }
   std::vector<SVector> *contour;
   void line(MCImageBuffer &imageBuffer, int startx, int starty, int endx, int endy);

private:
   SPoint _start, _end;
};

class CRaster
{
public:
   CRaster() {};
   virtual double value(double, double) { return (0); };
   virtual SPoint upper_bound() { return (SPoint(0, 0)); };
   virtual SPoint lower_bound() { return (SPoint(0, 0)); };
   virtual ~CRaster() {};
};

class CContourLevel
{
public:
   CContourLevel()
   {
      contour_lines = NULL;
      raw = NULL;
   };
   int dump(MCImageBuffer &imageBuffer, int l);
   int merge();
   int consolidate();
   std::vector<CContour *> *contour_lines;
   std::vector<SPair> *raw;
   ~CContourLevel();
};

class CContourMap
{
public:
   CContourMap();
   int generate_levels(double min, double max, int num);
   int add_segment(SPair t, int level);
   int dump(MCImageBuffer &imageBuffer);
   int contour(CRaster *r);
   int consolidate();
   CContourLevel *level(int i) { return ((*contour_level)[i]); }
   double alt(int i) { return (levels[i]); }
   ~CContourMap();

private:
   std::vector<CContourLevel *> *contour_level;
   int n_levels;
   double *levels;
};

class ToMap : public CRaster
{
public:
   ToMap(MCImageBuffer pngBuffer) { fDepthBuffer = pngBuffer; }
   double value(double x, double y);
   SPoint upper_bound();
   SPoint lower_bound();
   MCImageBuffer fDepthBuffer;
};

#ifdef __cplusplus
extern "C"
{
#endif

   void DoMarchingSquaresExample();
   void BakeContourLines(MCImageBuffer &depthImage);

#ifdef __cplusplus
}
#endif

#endif
